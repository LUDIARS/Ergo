#pragma once
/// Replay verification: run a scenario's inputs on the game under test with its side effects cut off, and
/// compare the events it emits with the recorded ones (spec/module/scenario.md).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ergo/scenario/scenario.h"

namespace ergo::scenario {

/// Where the game under test sends its events during a replay. In play the host routes events to the real
/// outlets (audio, score store, ...); in replay verification only this recorder receives them.
class EventSink {
public:
    virtual ~EventSink() = default;
    /// One event of the current tick, from `module` (the host knows which tick it is).
    virtual void emit(const std::string& module, const std::string& event, double value) = 0;
};

/// The game under test, as replay verification drives it.
class IReplayTarget {
public:
    virtual ~IReplayTarget() = default;
    /// Rebuild the game from a snapshot and the host's random state. False with `error` set when the
    /// snapshot cannot be read.
    virtual bool reset(std::uint64_t seed, const common::jsonm::JsonValue& initial_state, std::string& error) = 0;
    /// Run one tick with `input` (input.tick == tick), sending every event to `events`.
    virtual void step(std::uint64_t tick, const InputFrame& input, EventSink& events) = 0;
};

/// The first place where two event streams disagree.
struct EventDiff {
    std::uint64_t            tick = 0;  ///< the earlier tick of the two events (expected's when equal)
    std::string              module;    ///< that event's module
    std::optional<GameEvent> expected;  ///< nullopt when the recorded stream had no more events
    std::optional<GameEvent> got;       ///< nullopt when the replayed stream had no more events
};

/// The verdict of a comparison or a replay: ok when every compared event matched and none was missing or extra.
struct ReplayResult {
    bool                     ok = false;
    std::string              error;           ///< set when the replay could not run (reset failed)
    std::size_t              compared = 0;    ///< event pairs that matched before the first difference
    std::optional<EventDiff> first_diff;
    std::vector<GameEvent>   got;             ///< the compared part of the replayed stream
};

/// Events equal up to 1e-9 in value.
bool same_event(const GameEvent& lhs, const GameEvent& rhs) noexcept;

/// Compare two streams in tick order (within a tick, in the order they were emitted).
ReplayResult compare_events(const std::vector<GameEvent>& expected, const std::vector<GameEvent>& got);

/// Reset `target` from the scenario, feed inputs for ticks start_tick + 1 .. end_tick (no input where the
/// scenario has none) and compare the events after the pre-roll with the scenario's expected events.
ReplayResult run_replay(const Scenario& scenario, IReplayTarget& target);

/// {"schema":"ergo-scenario-result-v1","ok":...,"compared":N,"first_diff":{tick,module,expected,got}|null}
/// (and "error" when the replay could not run). One line, no trailing newline.
std::string replay_result_json(const ReplayResult& result);

} // namespace ergo::scenario
