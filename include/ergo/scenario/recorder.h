#pragma once
/// ScenarioRecorder — keeps the recent inputs, events and state snapshots of a play session, and turns
/// them into a Scenario when the player presses the capture key (spec/module/scenario.md).
///
/// Per tick the host calls, in this order:
///   recorder.record_tick(tick, input);                 // the input the game is about to get
///   ... game tick: each event -> recorder.record_event({tick, module, event, value})
///   if (recorder.wants_keyframe(tick)) recorder.record_keyframe(tick, rng_state, snapshot_json);
/// and on the capture key:  auto scenario = recorder.capture(pre_roll_ticks, error);
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>

#include "ergo/scenario/input_ring.h"
#include "ergo/scenario/scenario.h"

namespace ergo::scenario {

/// How much a ScenarioRecorder keeps.
struct RecorderOptions {
    std::size_t   input_capacity    = 3600;  ///< ticks of input kept (60 s at 60 Hz)
    std::uint64_t keyframe_interval = 60;    ///< a state snapshot every this many ticks (at least 1)
};

/// Keeps the recent part of a play session (inputs, events, keyframes) and makes a Scenario of it on demand.
/// Memory is bounded by `input_capacity`: older inputs, the events of those ticks and keyframes no replay
/// could start from are dropped as the session goes on.
class ScenarioRecorder {
public:
    /// A recorder with nothing recorded yet.
    explicit ScenarioRecorder(RecorderOptions options = {});

    /// The input the game is about to get for `tick` (input.tick is overwritten with `tick`).
    void record_tick(std::uint64_t tick, const InputFrame& input);
    /// An event the game emitted, stamped with the tick it happened on.
    void record_event(const GameEvent& event);
    /// True on the ticks where the host should call record_keyframe() (every keyframe_interval ticks).
    [[nodiscard]] bool wants_keyframe(std::uint64_t tick) const noexcept;
    /// The state after `tick` (and the host's random state then).
    void record_keyframe(std::uint64_t tick, std::uint64_t seed, common::jsonm::JsonValue state);

    /// The scenario from the oldest keyframe the kept inputs still cover up to the newest tick. nullopt with
    /// `error` set when there is no such keyframe yet, or it leaves no tick to compare after `pre_roll_ticks`.
    [[nodiscard]] std::optional<Scenario> capture(std::uint32_t pre_roll_ticks, std::string& error) const;

private:
    struct Keyframe {
        std::uint64_t            tick = 0;
        std::uint64_t            seed = 0;
        common::jsonm::JsonValue state;
    };
    void trim();

    RecorderOptions       options_;
    InputRing             inputs_;
    std::deque<GameEvent> events_;
    std::deque<Keyframe>  keyframes_;
};

} // namespace ergo::scenario
