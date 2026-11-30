#pragma once
#include <array>
#include <cstdint>

namespace reel {
constexpr uint32_t sample_rate = 48000;
constexpr uint32_t bar_seconds = 2;
constexpr uint32_t duration = 144;
enum class Scene { Day, Crossing, Train, Dusk, Rain, Night };
struct Cue {
    uint32_t second;
    float crowd;
    float daylight;
    float rain;
    unsigned music;
};
constexpr std::array cues{
    Cue{0, .55f, 1.f, 0.f, 0},
    Cue{24, 1.f, 1.f, 0.f, 0},
    Cue{48, .75f, .95f, 0.f, 0},
    Cue{72, .68f, .55f, 0.f, 1},
    Cue{96, .56f, .21f, .9f, 2},
    Cue{120, .22f, .03f, .32f, 3},
};
constexpr unsigned cue_at(double second) {
    unsigned index = 0;
    while (index + 1 < cues.size() && second >= cues[index + 1].second) ++index;
    return index;
}
inline float transition(double second, unsigned scene, float Cue::*member) {
    const auto previous = scene ? scene - 1 : scene;
    const auto elapsed = static_cast<float>(second - cues[scene].second);
    const float fraction = elapsed < 4.f ? elapsed / 4.f : 1.f;
    return cues[previous].*member + fraction * (cues[scene].*member - cues[previous].*member);
}
}
