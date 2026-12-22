#include "ergo/live_review/outbox.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <system_error>

#include "ergo/io/file.h"

namespace ergo::live_review {

namespace {

constexpr double kFirstRetrySeconds = 5.0;
constexpr double kMaxRetrySeconds   = 3600.0;

/// Only names this module writes: 36 chars of [0-9a-f-]. Anything else in the directory is ignored.
bool is_uuid_name(const std::string& id) {
    if (id.size() != 36) return false;
    for (std::size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        const bool dash = (i == 8 || i == 13 || i == 18 || i == 23);
        if (dash ? c != '-' : !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    }
    return true;
}

} // namespace

SendOutcome classify_response(const TransportResponse& response) {
    const int s = response.status;
    if (s == 200 || s == 201) return SendOutcome::Delivered;
    if (s == 401 || s == 403) return SendOutcome::NeedsConfig;
    if (s == 0 || response.timed_out || s == 408 || s == 429 || (s >= 500 && s <= 599)) return SendOutcome::Retry;
    return SendOutcome::Failed;  // 400 / 404 / 409 / 413, redirects (not followed) and other refusals
}

double retry_delay_seconds(unsigned attempt) {
    if (attempt <= 1) return kFirstRetrySeconds;
    const double d = kFirstRetrySeconds * std::pow(2.0, static_cast<double>(std::min(attempt - 1, 20u)));
    return std::min(d, kMaxRetrySeconds);
}

Outbox::Outbox(std::string directory) : directory_(std::move(directory)) {}

std::string Outbox::path_of(const std::string& id) const {
    std::string p = directory_;
    if (!p.empty() && p.back() != '/' && p.back() != '\\') p.push_back('/');
    return p + id + ".json";
}

std::size_t Outbox::total_bytes() const {
    std::size_t total = 0;
    for (const OutboxEntry& e : entries_) total += e.body.size();
    return total;
}

bool Outbox::can_accept(std::size_t bytes) const {
    return entries_.size() < kMaxEntries && total_bytes() + bytes <= kMaxBytes;
}

Outbox::AddResult Outbox::add(const std::string& id, std::string body) {
    if (!can_accept(body.size())) return AddResult::Full;
    if (!is_uuid_name(id)) return AddResult::WriteFailed;
    if (!io::ensure_directory(directory_)) return AddResult::WriteFailed;
    if (!io::write_file(path_of(id), body)) return AddResult::WriteFailed;
    OutboxEntry e;
    e.id   = id;
    e.body = std::move(body);
    entries_.push_back(std::move(e));
    return AddResult::Added;
}

std::size_t Outbox::load_existing() {
    std::error_code ec;
    std::filesystem::directory_iterator it(std::filesystem::path(directory_), ec);
    if (ec) return 0;
    std::vector<std::string> ids;
    const std::filesystem::directory_iterator end;
    for (; it != end; it.increment(ec)) {
        if (ec) break;
        // u8string: a name that is not representable in the narrow code page must not throw (no exceptions).
        const std::string name = it->path().filename().u8string();
        if (name.size() != 41 || name.compare(36, 5, ".json") != 0) continue;
        const std::string id = name.substr(0, 36);
        if (is_uuid_name(id)) ids.push_back(id);
    }
    std::sort(ids.begin(), ids.end());
    std::size_t loaded = 0;
    for (const std::string& id : ids) {
        if (find(id) || entries_.size() >= kMaxEntries) continue;
        std::string body;
        if (!io::read_file(path_of(id), body) || body.size() > kMaxBytes) continue;
        OutboxEntry e;
        e.id   = id;
        e.body = std::move(body);
        entries_.push_back(std::move(e));
        ++loaded;
    }
    return loaded;
}

std::vector<std::string> Outbox::take_due(double now) {
    std::vector<std::string> due;
    for (OutboxEntry& e : entries_) {
        const bool ready = e.state == OutboxState::Queued ||
                           (e.state == OutboxState::Waiting && e.next_attempt_at <= now);
        if (!ready) continue;
        e.state = OutboxState::Sending;
        due.push_back(e.id);
    }
    return due;
}

SendOutcome Outbox::on_response(const std::string& id, const TransportResponse& response, double now) {
    const SendOutcome outcome = classify_response(response);
    const auto it = std::find_if(entries_.begin(), entries_.end(),
                                 [&](const OutboxEntry& e) { return e.id == id; });
    if (it == entries_.end()) return outcome;
    it->last_status = response.status;
    it->attempts += 1;
    switch (outcome) {
    case SendOutcome::Delivered:
        io::remove_file(path_of(id));
        entries_.erase(it);
        break;
    case SendOutcome::Failed:
        it->state  = OutboxState::Failed;
        it->reason = "rejected (HTTP " + std::to_string(response.status) + ")";
        break;
    case SendOutcome::NeedsConfig:
        it->state  = OutboxState::NeedsConfig;
        it->reason = "not authorized (HTTP " + std::to_string(response.status) + ")";
        break;
    case SendOutcome::Retry:
        it->state           = OutboxState::Waiting;
        it->next_attempt_at = now + retry_delay_seconds(it->attempts);
        it->reason          = response.status == 0 ? (response.timed_out ? "timed out" : "no response")
                                                   : "retry (HTTP " + std::to_string(response.status) + ")";
        break;
    }
    return outcome;
}

void Outbox::retry_all() {
    for (OutboxEntry& e : entries_) {
        if (e.state == OutboxState::Failed || e.state == OutboxState::NeedsConfig || e.state == OutboxState::Waiting) {
            e.state = OutboxState::Queued;
        }
    }
}

bool Outbox::discard(const std::string& id) {
    const auto it = std::find_if(entries_.begin(), entries_.end(),
                                 [&](const OutboxEntry& e) { return e.id == id; });
    if (it == entries_.end() || it->state == OutboxState::Sending) return false;
    io::remove_file(path_of(id));
    entries_.erase(it);
    return true;
}

const OutboxEntry* Outbox::find(const std::string& id) const {
    for (const OutboxEntry& e : entries_) {
        if (e.id == id) return &e;
    }
    return nullptr;
}

} // namespace ergo::live_review
