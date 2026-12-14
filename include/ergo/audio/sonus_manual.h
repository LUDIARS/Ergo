#pragma once
#include <cstdint>

struct snd_system;

namespace ergo::audio::sonus {
/// Optional interoperability with Sonus' native API. Owner thread only, while
/// the engine runs Output::Manual. Borrowed until Engine::shutdown().
struct ManualDevice {
    snd_system* system = nullptr;
    uint32_t period_frames = 0;
    uint32_t channels = 0;
    uint32_t sample_rate = 0;
    uint32_t render_ahead_frames = 0; // target queue depth, including the next period
};
ManualDevice manual_device();

/// Capture interleaved PCM into a caller-owned buffer of at least
/// capacity_frames * manual_device().channels floats.
bool advance_output(uint32_t periods, float* pcm, uint32_t capacity_frames);
}
