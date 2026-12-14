#include "wave.h"
#include "timeline.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace reel {
namespace {
void little(std::ostream& stream, uint32_t value, unsigned bytes) {
    for (unsigned i = 0; i < bytes; ++i) {
        stream.put(static_cast<char>((value >> (8 * i)) & 255));
    }
}
}
Wave::Wave(const std::filesystem::path& path, uint32_t frames)
    : output_(path, std::ios::binary), remaining_(frames) {
    if (!output_) throw std::runtime_error("Cannot create WAV");
    const uint32_t bytes = frames * 4;
    output_.write("RIFF", 4);
    little(output_, bytes + 36, 4);
    output_.write("WAVEfmt ", 8);
    little(output_, 16, 4);
    little(output_, 1, 2);
    little(output_, 2, 2);
    little(output_, sample_rate, 4);
    little(output_, sample_rate * 4, 4);
    little(output_, 4, 2);
    little(output_, 16, 2);
    output_.write("data", 4);
    little(output_, bytes, 4);
}
void Wave::write(const float* pcm, uint32_t frames) {
    if (frames > remaining_) throw std::runtime_error("WAV frame count exceeded");
    for (uint32_t i = 0; i < frames * 2; ++i) {
        const auto value = std::isfinite(pcm[i]) ? pcm[i] : 0.f;
        const auto sample = static_cast<int16_t>(std::lround(std::clamp(value, -1.f, 1.f) * 32767.f));
        little(output_, static_cast<uint16_t>(sample), 2);
    }
    remaining_ -= frames;
    if (!output_) throw std::runtime_error("WAV write failed");
}
void Wave::finish() {
    output_.close();
    if (remaining_ || !output_) throw std::runtime_error("Incomplete WAV");
}
}
