#pragma once
#include "timeline.h"
#include <algorithm>
#include <array>

namespace reel {
using Point3 = std::array<float, 3>;
inline Point3 camera_position(double second) {
    constexpr Point3 route[]{{12,2,28}, {10,2,9}, {-3,2,-6}, {-13,5,-12},
                             {-19,8,1}, {-11,7,13}, {4,6,22}};
    const auto segment = cue_at(second);
    const auto& a = route[segment ? segment-1 : 0];
    const auto& b = route[segment];
    const auto& c = route[segment+1];
    const auto& d = route[std::min(segment+2u, 6u)];
    const auto t = static_cast<float>((second-cues[segment].second) / 24.0);
    Point3 position{};
    for (unsigned i = 0; i < position.size(); ++i) {
        position[i] = .5f * (2*b[i] + t*((-a[i]+c[i]) + t*((2*a[i]-5*b[i]+4*c[i]-d[i]) +
                       t*(-a[i]+3*b[i]-3*c[i]+d[i]))));
    }
    return position;
}
}
