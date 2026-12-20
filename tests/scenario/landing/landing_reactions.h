#pragma once
/// The landing game's audio, visual and score modules. Each has its own rule:
///   audio  — a "thud" on the tick physics reports "landed" (volume = impact speed)
///   visual — "dust" on the tick the body's position reaches the ground (it reads the position directly)
///   score  — 10 points per "landed", reporting the running total
/// In play these would drive a speaker, particles and the save data; here they only emit events, and the
/// host decides where events go (in replay verification: nowhere but the comparison).
#include <vector>

#include "ergo/scenario/replay.h"
#include "landing_physics.h"

namespace ergo::scenario::landing {

class LandingAudio {
public:
    void on_physics(const std::vector<PhysicsEvent>& events, EventSink& sink) const {
        for (const PhysicsEvent& event : events) {
            if (event.event == "landed") {
                sink.emit("audio", "thud", event.value);
            }
        }
    }
};

class LandingVisual {
public:
    void observe(double y_before, double y_after, EventSink& sink) const {
        if (y_before > 0.0 && y_after <= 0.0) {
            sink.emit("visual", "dust", 0.0);
        }
    }
};

class LandingScore {
public:
    void on_physics(const std::vector<PhysicsEvent>& events, double& points, EventSink& sink) const {
        for (const PhysicsEvent& event : events) {
            if (event.event == "landed") {
                points += kPointsPerLanding;
                sink.emit("score", "points", points);
            }
        }
    }

    static constexpr double kPointsPerLanding = 10.0;
};

} // namespace ergo::scenario::landing
