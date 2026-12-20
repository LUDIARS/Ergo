#pragma once
/// ergo-scenario-v1: a recorded stretch of play (initial state + inputs) and the events it produced
/// (spec/module/scenario.md).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "ergo/common/json_min.h"

namespace ergo::scenario {

inline constexpr const char* kScenarioSchema = "ergo-scenario-v1";
inline constexpr std::size_t kAxisCount      = 4;

/// The input of one tick, as the host fed it to the game.
struct InputFrame {
    std::uint64_t                   tick    = 0;
    std::uint32_t                   buttons = 0;  ///< bit set
    std::array<float, kAxisCount>   axes{};

    /// True when no button is pressed and every axis is at 0 (a tick a scenario need not write).
    [[nodiscard]] bool empty() const noexcept;
};

/// One game event (module = "physics" / "audio" / "visual" / "score" / ...), stamped with its tick.
struct GameEvent {
    std::uint64_t tick = 0;
    std::string   module;
    std::string   event;
    double        value = 0.0;
};

/// A stretch of play to replay: the state to start from, the inputs that followed, and the events the
/// recording build emitted for them.
struct Scenario {
    std::uint64_t                  seed           = 0;  ///< the host's random state at start_tick
    std::uint64_t                  start_tick     = 0;  ///< initial_state is the state after this tick
    std::uint64_t                  end_tick       = 0;  ///< the last tick recorded; replay runs through it
    std::uint32_t                  pre_roll_ticks = 0;  ///< replayed but not compared
    common::jsonm::JsonValue       initial_state;       ///< the game's own snapshot
    std::vector<InputFrame>        inputs;              ///< ticks in (start_tick, end_tick], ascending; gaps = no input
    std::vector<GameEvent>         expected_events;     ///< ticks in (start_tick + pre_roll_ticks, end_tick]

    /// The first tick whose events are compared.
    [[nodiscard]] std::uint64_t first_compared_tick() const noexcept { return start_tick + pre_roll_ticks + 1; }
};

} // namespace ergo::scenario
