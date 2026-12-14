#pragma once
#include <cstdint>
namespace reel {
enum class Stem { Crowd, Vehicle, Effects };
double sound_sample(Stem stem, uint64_t sample, unsigned channel, unsigned group);
}
