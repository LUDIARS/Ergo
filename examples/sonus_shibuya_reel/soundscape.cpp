#include "soundscape.h"
#include "timeline.h"
#include <algorithm>
#include <cmath>

namespace reel {
namespace {
constexpr double tau = 6.283185307179586;
double tone(double cycles) { return std::sin(tau * cycles); }

double noise(uint64_t sample, uint32_t seed) {
    auto value = static_cast<uint32_t>(sample) ^ seed;
    value = (value ^ (value >> 16)) * 0x7feb352du;
    value = (value ^ (value >> 15)) * 0x846ca68bu;
    return static_cast<double>(value ^ (value >> 16)) / 2147483648.0 - 1.0;
}

double crowd(uint64_t sample, double time, unsigned group, unsigned scene) {
    double voices = 0;
    for (uint32_t i = group*3; i < group*3+3; ++i) {
        const double grain = time * (2.3 + i * .17) + i * .137;
        const double envelope = std::pow(std::max(0.0, tone(grain)), 2);
        const double formants = tone(time * (440 + i * 34)) +
                                .65 * tone(time * (1160 + i * 81));
        voices += envelope * formants * noise(sample, 47 * i + 31);
    }
    return .06 * transition(time, scene, &Cue::crowd) * voices;
}

double effects(uint64_t sample, double time, unsigned channel, unsigned scene) {
    const double local = time - cues[scene].second;
    double value = .007 * tone(time * 53) + .004 * tone(time * 87);
    const auto left = channel ? .25 : .75;
    const auto right = 1 - left;
    // Two small, unrelated rhythmic patterns suggest a vending compressor and
    // a distant display without using a recorded voice or recognizable tune.
    value += left * .008 * tone(time * 138) * (.55 + .45 * tone(time * .23));
    value += right * .005 * (tone(time * 311) + .31 * tone(time * 791)) *
             (.55 + .45 * tone(time * 1.17));
    if (scene == 1 && local < 10) {
        const double pulse = std::fmod(local * 3, 1.0);
        value += .085 * std::exp(-pulse * 14) *
                 (tone(local * 789) + .33 * tone(local * 1201));
    }
    if (scene == 2) {
        const auto rail = local - 8;
        value += .07 * std::exp(-rail * rail * .07) *
                 (.4 * tone(local * 41) + .4 * tone(local * 115) + noise(sample, 60));
    }
    const auto rain = transition(time, scene, &Cue::rain);
    const auto splash = std::exp(-std::fmod(time * 2.09 + channel * .31, 1.0) * 35);
    value += rain * (.042 + .066 * splash) * noise(sample, 319 + channel);
    if (scene >= 3) value += .009 * tone(time * 101) * (1 + .35 * tone(time * 1.3));
    return value;
}

double vehicle(uint64_t sample, double time, unsigned scene, unsigned kind) {
    if (scene != 2) return 0;
    const double local = time - cues[scene].second;
    const auto travel = std::fmod(local + 2 * kind, 6.0 + 2 * kind) - 3;
    const auto phase = local * (84 - kind * 39) - 1.9 * travel * travel;
    return (.16 * tone(phase) + .028 * noise(sample, 652 + kind)) / (1 + travel * travel * .65);
}
}

double sound_sample(Stem stem, uint64_t sample, unsigned channel, unsigned group) {
    const double time = static_cast<double>(sample) / sample_rate;
    const auto scene = cue_at(time);
    switch (stem) {
    case Stem::Crowd:
        return crowd(sample, time, group, scene) +
            (sample > 2779 ? .23 * crowd(sample - 2779, time - 2779.0 / sample_rate,
                                         group, cue_at(time - 2779.0 / sample_rate)) : 0);
    case Stem::Vehicle: return vehicle(sample, time, scene, group);
    case Stem::Effects: return effects(sample, time, channel, scene);
    }
    return 0;
}
}
