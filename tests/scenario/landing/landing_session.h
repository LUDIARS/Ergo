#pragma once
/// A scripted play session of the landing game, recorded the way a host records one: the input of every
/// tick, the events, a keyframe every 60 ticks, and the capture key pressed at the last tick.
/// tests/scenario/data/landing_sync.scenario.json is this session recorded with the correct build.
#include <cstdint>

#include "ergo/scenario/scenario.h"
#include "landing_physics.h"

namespace ergo::scenario::landing {

struct SessionPlan {
    std::uint64_t seed              = 0x9E3779B97F4A7C15ull;  ///< above 2^53: written as a string
    std::uint64_t ticks             = 400;
    std::uint64_t input_capacity    = 300;  ///< the ring wraps: the capture starts mid-session
    std::uint64_t keyframe_interval = 60;
    std::uint32_t pre_roll_ticks    = 30;
};

/// The input the script gives at `tick` (jumps at fixed ticks, a stretch of stick input).
InputFrame scripted_input(std::uint64_t tick);

/// Play the script on a game built with `config` and capture the scenario. Empty `inputs` and events on a
/// capture failure (which the fixed plan never hits).
Scenario record_session(const PhysicsConfig& config, const SessionPlan& plan = {});

} // namespace ergo::scenario::landing
