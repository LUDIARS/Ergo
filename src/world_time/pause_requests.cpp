#include "pause_requests.h"

#include <algorithm>

namespace ergo::world_time::detail {

namespace {

bool is_utf8_continuation(char c) {
    return (static_cast<unsigned char>(c) & 0xC0u) == 0x80u;
}

} // namespace

std::string truncate_reason(std::string_view reason, std::size_t max_bytes) {
    if (reason.size() <= max_bytes) return std::string(reason);
    std::size_t end = max_bytes;
    while (end > 0 && is_utf8_continuation(reason[end])) --end;
    return std::string(reason.substr(0, end));
}

bool PauseRequests::in_use(PauseToken token) const {
    return std::any_of(entries_.begin(), entries_.end(),
                       [token](const Entry& e) { return e.token == token; });
}

PauseToken PauseRequests::next_token() {
    // Monotonic, skipping 0 (invalid) and any token still held after a wrap.
    do {
        ++last_token_;
    } while (last_token_ == 0 || in_use(last_token_));
    return last_token_;
}

PauseToken PauseRequests::acquire(std::string_view reason) {
    const PauseToken token = next_token();
    entries_.push_back(Entry{token, truncate_reason(reason, kMaxReasonBytes)});
    return token;
}

void PauseRequests::release(PauseToken token) {
    if (token == 0) return;
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [token](const Entry& e) { return e.token == token; }),
                   entries_.end());
}

} // namespace ergo::world_time::detail
