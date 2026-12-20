#pragma once
/// The landing game's physics module: one body that jumps, falls and lands on the ground (y = 0).
/// `landing_detect_delay_ticks` is the knob of the regression test: 0 is the correct build, 1 detects the
/// landing one tick late — every module still passes its own unit test, only the integration breaks.
#include <cstdint>
#include <string>
#include <vector>

namespace ergo::scenario::landing {

/// splitmix64: the whole generator state is one 64-bit number, so a keyframe can carry it as the seed.
struct Rng {
    std::uint64_t state = 0;
    std::uint64_t next() noexcept;
};

struct PhysicsConfig {
    double        gravity                    = 0.05;  ///< per tick, per tick
    double        jump_speed                 = 1.0;   ///< the slowest jump
    double        jump_speed_step            = 0.25;  ///< a jump is jump_speed + step * (roll % 3)
    std::uint32_t landing_detect_delay_ticks = 0;
};

struct Body {
    double y        = 0.0;
    double vy       = 0.0;
    bool   grounded = true;
    int    pending  = -1;   ///< ticks until the landing is detected, -1 when none is pending
    double impact   = 0.0;  ///< the falling speed at contact
};

/// What physics tells the other modules this tick ("jump" / "landed", with a speed).
struct PhysicsEvent {
    std::string event;
    double      value = 0.0;
};

class LandingPhysics {
public:
    explicit LandingPhysics(PhysicsConfig config) : config_(config) {}

    /// One tick: jump when grounded and asked to, fall, touch the ground, detect the landing.
    std::vector<PhysicsEvent> step(Body& body, bool jump_pressed, Rng& rng) const;

private:
    PhysicsConfig config_;
};

} // namespace ergo::scenario::landing
