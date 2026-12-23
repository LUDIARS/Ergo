#pragma once
/// The games connected to /situation/ws (ergo_situation_link): what each said in `hello`, its
/// latest `state`, its last stage reports, and the requests that wait for its `ack`.
/// Thread safe: frames arrive on the connections' threads, the HTTP routes read and wait on theirs.
#include "../common/json_util.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::plugins::situation {

/// One connected game, as `GET live` shows it.
struct GameInfo {
    uint64_t                 conn = 0;    ///< the connection's id
    std::string              app;         ///< `hello.app`
    std::vector<std::string> caps;        ///< `hello.caps` (pin / preview / stage / capture / goto / reload)
    std::string              set_hash;    ///< `hello.set_hash`
    JsonValue                state;       ///< the latest `state` frame (null before the first)
    std::vector<JsonValue>   reports;     ///< the last `stage_report` frames, oldest first

    /// True when `hello.caps` lists `cap`.
    bool can(const std::string& cap) const;
};

/// How a relayed request ended.
struct RelayOutcome {
    bool        answered = false;   ///< false: no `ack` within the time limit
    bool        ok       = false;   ///< the game's `ack.ok`
    std::string error;              ///< the game's `ack.error`, or why it never answered
    JsonValue   recipe;             ///< `stage_captured.recipe` (capture only)
};

class LiveGames {
public:
    /// Reports kept per game.
    static constexpr std::size_t kMaxReports = 20;

    /// A frame from connection `conn`. Unknown types and frames before `hello` are dropped.
    void on_frame(uint64_t conn, const JsonValue& frame);
    /// The connection closed: forget the game and end its waiting requests.
    void remove(uint64_t conn);

    /// Every game that said `hello`, by connection id.
    std::vector<GameInfo> games() const;
    /// The game named `app`; with an empty `app`, the only game when exactly one is connected.
    std::optional<GameInfo> find(const std::string& app) const;
    /// Grows when what `GET live` answers changed (a `state` changes it at most 5 times a second).
    uint64_t revision() const;

    /// Start waiting for the answer to a request sent to `conn`; returns its `seq`.
    /// `wants_recipe`: the request is answered by `stage_captured` after the `ack`.
    uint64_t begin(uint64_t conn, bool wants_recipe);
    /// Block until the request `seq` is answered or `timeout` passes, then forget it.
    RelayOutcome wait(uint64_t seq, std::chrono::milliseconds timeout);

private:
    struct Game {
        GameInfo                              info;
        std::string                           shown_state;   ///< the state text at the last revision bump
        std::chrono::steady_clock::time_point shown_at{};
    };
    struct Pending {
        uint64_t     conn         = 0;
        bool         wants_recipe = false;
        bool         done         = false;
        RelayOutcome outcome;
    };
    void on_hello(uint64_t conn, const JsonValue& frame);
    void on_state(Game& game, const JsonValue& frame);
    void on_ack(const JsonValue& frame);
    void on_captured(const JsonValue& frame);

    mutable std::mutex          mtx_;
    std::condition_variable     answered_;
    std::map<uint64_t, Game>    games_;
    std::map<uint64_t, Pending> pending_;
    uint64_t                    next_seq_ = 1;
    uint64_t                    revision_ = 0;
};

} // namespace ergo::studio::plugins::situation
