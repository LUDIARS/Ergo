#pragma once
/// The landing game: physics, audio, visual and score wired together, plus its snapshot (the keyframe state)
/// and the IReplayTarget that replay verification drives.
#include <cstdint>
#include <string>

#include "ergo/scenario/replay.h"
#include "landing_physics.h"
#include "landing_reactions.h"

namespace ergo::scenario::landing {

inline constexpr std::uint32_t kJumpButton = 1u;

class LandingGame {
public:
    explicit LandingGame(PhysicsConfig config) : physics_(config) {}

    /// A fresh game: the body at rest on the ground, no points.
    void reset(std::uint64_t seed);
    /// The game from a snapshot(). False with `error` set when `state` is not one.
    bool restore(std::uint64_t seed, const common::jsonm::JsonValue& state, std::string& error);
    [[nodiscard]] common::jsonm::JsonValue snapshot() const;
    [[nodiscard]] std::uint64_t            random_state() const noexcept { return rng_.state; }
    [[nodiscard]] const Body&              body() const noexcept { return body_; }
    [[nodiscard]] double                   points() const noexcept { return points_; }

    /// One tick, modules in a fixed order: physics, audio, visual, score.
    void step(const InputFrame& input, EventSink& sink);

private:
    LandingPhysics physics_;
    LandingAudio   audio_;
    LandingVisual  visual_;
    LandingScore   score_;
    Body           body_;
    Rng            rng_;
    double         points_ = 0.0;
};

/// Replay verification's view of the landing game.
class LandingReplayTarget final : public IReplayTarget {
public:
    explicit LandingReplayTarget(PhysicsConfig config) : game_(config) {}

    bool reset(std::uint64_t seed, const common::jsonm::JsonValue& initial_state, std::string& error) override {
        return game_.restore(seed, initial_state, error);
    }
    void step(std::uint64_t /*tick*/, const InputFrame& input, EventSink& events) override { game_.step(input, events); }

private:
    LandingGame game_;
};

} // namespace ergo::scenario::landing
