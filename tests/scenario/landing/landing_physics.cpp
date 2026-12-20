#include "landing_physics.h"

namespace ergo::scenario::landing {

std::uint64_t Rng::next() noexcept {
    state += 0x9E3779B97F4A7C15ull;
    std::uint64_t mixed = state;
    mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ull;
    mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
    return mixed ^ (mixed >> 31);
}

std::vector<PhysicsEvent> LandingPhysics::step(Body& body, bool jump_pressed, Rng& rng) const {
    std::vector<PhysicsEvent> events;
    if (body.grounded && jump_pressed) {
        body.vy       = config_.jump_speed + config_.jump_speed_step * static_cast<double>(rng.next() % 3);
        body.grounded = false;
        events.push_back({"jump", body.vy});
    }
    if (!body.grounded && body.pending < 0) {
        body.vy -= config_.gravity;
        body.y += body.vy;
        if (body.y <= 0.0) {
            body.impact  = -body.vy;
            body.y       = 0.0;
            body.vy      = 0.0;
            body.pending = static_cast<int>(config_.landing_detect_delay_ticks);  // counted down below
        }
    }
    if (body.pending == 0) {
        body.grounded = true;
        body.pending  = -1;
        events.push_back({"landed", body.impact});
    } else if (body.pending > 0) {
        --body.pending;
    }
    return events;
}

} // namespace ergo::scenario::landing
