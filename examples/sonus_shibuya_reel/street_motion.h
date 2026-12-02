#pragma once

#include "camera_route.h"
#include <cmath>

namespace reel {
constexpr unsigned crowd_capacity = 320;
constexpr unsigned foot_sources = 8;
constexpr unsigned traffic_sources = 4;
constexpr unsigned traffic_train = 3;
constexpr double stride_rate = 8.0;
constexpr double train_begin = 54;
constexpr double train_end = 59;

enum class Motion : unsigned { Idle, Walk, Crossing, Traffic, Train };

struct StreetRoute {
    Point3 start, end;
    float speed = 0;
    float phase = 0;
    Motion motion = Motion::Idle;
};

inline float crowd_density(double second) {
    return transition(second, cue_at(second), &Cue::crowd);
}

inline unsigned pedestrian_count(double second) {
    return static_cast<unsigned>(crowd_capacity * crowd_density(second));
}

inline bool walk_signal(double second) {
    return std::fmod(second, 24.0) < 12.0;
}

inline bool train_visible(double second) {
    return second >= train_begin && second <= train_end;
}

inline Point3 street_position(const StreetRoute& route, double second) {
    const float dx = route.end[0] - route.start[0];
    const float dz = route.end[2] - route.start[2];
    const auto length = std::max(1.f, std::sqrt(dx*dx + dz*dz));
    const auto local = std::fmod(second, 24.0);
    double fraction = 0;
    switch (route.motion) {
    case Motion::Idle: break;
    case Motion::Walk:
        fraction = std::fmod(second * route.speed / length + route.phase, 1.0);
        break;
    case Motion::Traffic: {
        const auto active = std::floor(second / 24.0) * 12.0 + std::max(0.0, local - 12.0);
        fraction = std::fmod(active * route.speed / length + route.phase, 1.0);
        break;
    }
    case Motion::Crossing:
        fraction = std::clamp((std::min(local, 12.0) - route.phase) * route.speed / length, 0.0, 1.0);
        if (static_cast<unsigned>(second / 24.0) % 2) fraction = 1.0 - fraction;
        break;
    case Motion::Train:
        fraction = std::clamp((second - train_begin) / (train_end - train_begin), 0.0, 1.0);
        break;
    }
    Point3 position{};
    for (unsigned axis = 0; axis < 3; ++axis) {
        position[axis] = route.start[axis] + static_cast<float>(fraction) * (route.end[axis] - route.start[axis]);
    }
    return position;
}
}
