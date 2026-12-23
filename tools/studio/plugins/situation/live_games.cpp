#include "live_games.h"

#include <algorithm>
#include <cmath>

namespace ergo::studio::plugins::situation {

namespace {

/// A `state` redraws the tab at most this often (a blending key changes it every tick).
constexpr std::chrono::milliseconds kStateRedraw{200};

std::string text_of(const JsonValue& frame, const char* key) {
    const JsonValue* v = field(frame, key);
    return v != nullptr ? v->as_string() : std::string();
}

/// `seq` of a frame as the counter begin() handed out; 0 when it is missing or not a whole number.
uint64_t seq_of(const JsonValue& frame) {
    const JsonValue* v = field(frame, "seq");
    if (v == nullptr || !v->is_number() || !std::isfinite(v->n) || v->n < 1.0 || v->n > 9.0e15) return 0;
    return static_cast<uint64_t>(v->n);
}

} // namespace

bool GameInfo::can(const std::string& cap) const { return std::find(caps.begin(), caps.end(), cap) != caps.end(); }

void LiveGames::on_frame(uint64_t conn, const JsonValue& frame) {
    const std::string type = text_of(frame, "type");
    std::lock_guard<std::mutex> lk(mtx_);
    if (type == "hello") return on_hello(conn, frame);
    const auto it = games_.find(conn);
    if (it == games_.end()) return;   // a game speaks only after its hello
    if (type == "state") return on_state(it->second, frame);
    if (type == "ack") return on_ack(frame);
    if (type == "stage_captured") return on_captured(frame);
    if (type != "stage_report") return;
    std::vector<JsonValue>& reports = it->second.info.reports;
    reports.push_back(deep_copy(frame));
    if (reports.size() > kMaxReports) reports.erase(reports.begin());
    ++revision_;
}

void LiveGames::on_hello(uint64_t conn, const JsonValue& frame) {
    Game& game         = games_[conn];
    game.info.conn     = conn;
    game.info.app      = text_of(frame, "app");
    game.info.set_hash = text_of(frame, "set_hash");
    game.info.caps.clear();
    if (const JsonValue* caps = field(frame, "caps"); caps != nullptr && caps->is_array()) {
        for (const JsonValue& cap : *caps->a) {
            if (cap.is_string() && game.info.caps.size() < 32) game.info.caps.push_back(cap.s);
        }
    }
    if (game.info.app.empty()) game.info.app = "anonymous";
    ++revision_;
}

void LiveGames::on_state(Game& game, const JsonValue& frame) {
    game.info.state = deep_copy(frame);
    const auto        now  = std::chrono::steady_clock::now();
    const std::string text = to_json(frame);
    if (text == game.shown_state || now - game.shown_at < kStateRedraw) return;
    game.shown_state = text;
    game.shown_at    = now;
    ++revision_;
}

void LiveGames::on_ack(const JsonValue& frame) {
    const auto it = pending_.find(seq_of(frame));
    if (it == pending_.end()) return;
    Pending& pending         = it->second;
    const JsonValue* ok      = field(frame, "ok");
    pending.outcome.answered = true;
    pending.outcome.ok       = ok != nullptr && ok->as_bool();
    pending.outcome.error    = text_of(frame, "error");
    // A capture that the game accepted is finished by the `stage_captured` that follows.
    pending.done = !(pending.wants_recipe && pending.outcome.ok);
    if (pending.done) answered_.notify_all();
}

void LiveGames::on_captured(const JsonValue& frame) {
    const auto it = pending_.find(seq_of(frame));
    if (it == pending_.end() || !it->second.wants_recipe) return;
    const JsonValue* recipe = field(frame, "recipe");
    Pending&         pending = it->second;
    pending.outcome.answered = true;
    pending.outcome.ok       = recipe != nullptr && recipe->is_object();
    if (pending.outcome.ok) pending.outcome.recipe = deep_copy(*recipe);
    else pending.outcome.error = "the game sent no recipe";
    pending.done = true;
    answered_.notify_all();
}

void LiveGames::remove(uint64_t conn) {
    std::lock_guard<std::mutex> lk(mtx_);
    if (games_.erase(conn) > 0) ++revision_;
    for (auto& [seq, pending] : pending_) {
        if (pending.conn != conn || pending.done) continue;
        pending.outcome.answered = true;
        pending.outcome.ok       = false;
        pending.outcome.error    = "the game disconnected";
        pending.done             = true;
    }
    answered_.notify_all();
}

std::vector<GameInfo> LiveGames::games() const {
    std::lock_guard<std::mutex> lk(mtx_);
    std::vector<GameInfo> out;
    for (const auto& [conn, game] : games_) out.push_back(game.info);
    return out;
}

std::optional<GameInfo> LiveGames::find(const std::string& app) const {
    std::lock_guard<std::mutex> lk(mtx_);
    if (app.empty()) {
        if (games_.size() != 1) return std::nullopt;
        return games_.begin()->second.info;
    }
    for (const auto& [conn, game] : games_) {
        if (game.info.app == app) return game.info;
    }
    return std::nullopt;
}

uint64_t LiveGames::revision() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return revision_;
}

uint64_t LiveGames::begin(uint64_t conn, bool wants_recipe) {
    std::lock_guard<std::mutex> lk(mtx_);
    const uint64_t seq = next_seq_++;
    Pending        pending;
    pending.conn         = conn;
    pending.wants_recipe = wants_recipe;
    pending_[seq]        = std::move(pending);
    return seq;
}

RelayOutcome LiveGames::wait(uint64_t seq, std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lk(mtx_);
    const auto it = pending_.find(seq);
    if (it == pending_.end()) return {};
    answered_.wait_for(lk, timeout, [&] { return it->second.done; });
    RelayOutcome out = it->second.done ? it->second.outcome : RelayOutcome{};
    if (!it->second.done) out.error = "the game did not answer in time";
    pending_.erase(it);
    return out;
}

} // namespace ergo::studio::plugins::situation
