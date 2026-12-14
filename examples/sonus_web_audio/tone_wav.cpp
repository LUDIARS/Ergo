#include "tone_wav.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <vector>

namespace sonus_web_example {
namespace {

constexpr uint32_t kRate = 48000;

void put_u32(std::vector<uint8_t>& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
}
void put_u16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v));
    out.push_back(static_cast<uint8_t>(v >> 8));
}
void put_tag(std::vector<uint8_t>& out, const char* tag) {
    out.insert(out.end(), tag, tag + 4);
}

} // namespace

bool write_tone_wav(const std::string& path, double frequency, double seconds) {
    const uint32_t frames = static_cast<uint32_t>(seconds * kRate);
    const uint32_t fade   = kRate / 200;  // 5 ms: no click at either end
    const double   pi     = 3.14159265358979323846;

    std::vector<uint8_t> wav;
    put_tag(wav, "RIFF");
    put_u32(wav, 36 + frames * 2);
    put_tag(wav, "WAVE");
    put_tag(wav, "fmt ");
    put_u32(wav, 16);
    put_u16(wav, 1);          // PCM
    put_u16(wav, 1);          // mono
    put_u32(wav, kRate);
    put_u32(wav, kRate * 2);  // bytes per second
    put_u16(wav, 2);          // block align
    put_u16(wav, 16);         // bits per sample
    put_tag(wav, "data");
    put_u32(wav, frames * 2);
    for (uint32_t i = 0; i < frames; ++i) {
        const double edge = std::min({1.0, static_cast<double>(i) / fade, static_cast<double>(frames - i) / fade});
        const double s    = 0.5 * edge * std::sin(2.0 * pi * frequency * i / kRate);
        put_u16(wav, static_cast<uint16_t>(static_cast<int16_t>(std::lround(s * 32767.0))));
    }

    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(wav.data()), static_cast<std::streamsize>(wav.size()));
    return static_cast<bool>(f);
}

} // namespace sonus_web_example
