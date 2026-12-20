#include "landing_game.h"

#include <cmath>

namespace ergo::scenario::landing {
namespace {

using common::jsonm::JsonValue;

/// Every snapshot key is required and a finite number (grounded is a bool).
bool read_number(const JsonValue& state, const char* key, double& out, std::string& error) {
    const JsonValue* value = state.find(key);
    if (value == nullptr || !value->is_number() || !std::isfinite(value->n)) {
        error = std::string("initial_state.") + key + ": missing or not a number";
        return false;
    }
    out = value->n;
    return true;
}

} // namespace

void LandingGame::reset(std::uint64_t seed) {
    body_      = Body{};
    rng_.state = seed;
    points_    = 0.0;
}

bool LandingGame::restore(std::uint64_t seed, const JsonValue& state, std::string& error) {
    if (!state.is_object()) {
        error = "initial_state: not an object";
        return false;
    }
    Body   body;
    double pending = 0.0;
    double points  = 0.0;
    if (!read_number(state, "y", body.y, error) || !read_number(state, "vy", body.vy, error) ||
        !read_number(state, "impact", body.impact, error) || !read_number(state, "pending", pending, error) ||
        !read_number(state, "points", points, error)) {
        return false;
    }
    const JsonValue* grounded = state.find("grounded");
    if (grounded == nullptr || !grounded->is_bool()) {
        error = "initial_state.grounded: missing or not a bool";
        return false;
    }
    if (pending < -1.0 || pending > 1000.0 || std::floor(pending) != pending) {
        error = "initial_state.pending: must be a whole number from -1 to 1000";
        return false;
    }
    body.grounded = grounded->b;
    body.pending  = static_cast<int>(pending);
    body_         = body;
    rng_.state    = seed;
    points_       = points;
    return true;
}

JsonValue LandingGame::snapshot() const {
    JsonValue state = JsonValue::make_object();
    state.set("y", JsonValue::make_number(body_.y));
    state.set("vy", JsonValue::make_number(body_.vy));
    state.set("grounded", JsonValue::make_bool(body_.grounded));
    state.set("pending", JsonValue::make_number(body_.pending));
    state.set("impact", JsonValue::make_number(body_.impact));
    state.set("points", JsonValue::make_number(points_));
    return state;
}

void LandingGame::step(const InputFrame& input, EventSink& sink) {
    const double y_before = body_.y;
    const auto   events   = physics_.step(body_, (input.buttons & kJumpButton) != 0, rng_);
    for (const PhysicsEvent& event : events) {
        sink.emit("physics", event.event, event.value);
    }
    audio_.on_physics(events, sink);
    visual_.observe(y_before, body_.y, sink);
    score_.on_physics(events, points_, sink);
}

} // namespace ergo::scenario::landing
