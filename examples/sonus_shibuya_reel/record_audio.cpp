#include "record_audio.h"
#include "reel_bank.h"
#include "soundscape.h"
#include "timeline.h"
#include "wave.h"
#include "ergo/audio/audio_engine.h"
#include "ergo/audio/sonus_manual.h"
#include "ergo/audio/sonus_options.h"
#include <snd/sonus.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <fstream>
#include <stdexcept>
#include <thread>
#include <vector>
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <timeapi.h>

namespace reel {
namespace sonus = ergo::audio::sonus;
namespace audio = ergo::audio;
namespace {
struct Voice {
    Stem stem;
    uint64_t origin;
    uint64_t offset;
    unsigned group = 0;
    const std::vector<float>* impact = nullptr;
};

std::vector<float> read_impact(const std::filesystem::path& path) {
    if (path.empty()) return {};
    const auto size = std::filesystem::file_size(path);
    if (!size || size % 2 || size > 4 * sample_rate) {
        throw std::runtime_error("Impact must be at most two seconds of mono 48 kHz PCM16");
    }
    std::ifstream file(path, std::ios::binary);
    std::vector<unsigned char> bytes(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(bytes.data()), bytes.size())) {
        throw std::runtime_error("Cannot read impact PCM");
    }
    std::vector<float> samples(bytes.size() / 2);
    for (size_t i = 0; i < samples.size(); ++i) {
        const int value = bytes[2*i] | (static_cast<int>(bytes[2*i+1]) << 8);
        samples[i] = static_cast<float>(value >= 32768 ? value - 65536 : value) / 32768.f;
    }
    return samples;
}

void SND_CALL render_stem(void* pointer, float* const* output, uint32_t channels,
                          uint32_t frames, const snd_render_context* ctx) {
    const auto& voice = *static_cast<const Voice*>(pointer);
    for (uint32_t i = 0; i < frames; ++i) {
        const auto clock = ctx->clock_sample + i;
        const auto sample = clock >= voice.origin ? clock - voice.origin + voice.offset : 0;
        constexpr uint64_t impact_start = 56 * sample_rate;
        const float impact = voice.impact && sample >= impact_start &&
            sample - impact_start < voice.impact->size() ? (*voice.impact)[sample - impact_start] : 0.f;
        for (uint32_t c = 0; c < channels; ++c) {
            output[c][i] = static_cast<float>(sound_sample(voice.stem, sample, c, voice.group)) + .22f*impact;
        }
    }
}
struct EngineSession {
    ~EngineSession() { audio::shutdown(); }
};
// Sonus manual output waits for its render-ahead buffer with short sleeps.
// Keep Windows from rounding each of those waits to a full scheduler tick.
struct RecorderTimer {
    bool active = timeBeginPeriod(1) == TIMERR_NOERROR;
    ~RecorderTimer() { if (active) timeEndPeriod(1); }
};
uint32_t sample_at(uint32_t frame, uint32_t fps) {
    return static_cast<uint32_t>(static_cast<uint64_t>(frame) * sample_rate / fps);
}

void wait_for_render_ahead(const sonus::ManualDevice& device, uint32_t consumed) {
    const auto expected = consumed + device.render_ahead_frames;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    do {
        audio::update();
        snd_stats stats{};
        if (snd_get_stats(device.system, &stats) == SND_OK && stats.clock_sample == expected) {
            return;
        }
        if (stats.clock_sample > expected || stats.underruns) break;
        std::this_thread::sleep_for(std::chrono::microseconds(50));
    } while (std::chrono::steady_clock::now() < deadline);
    throw std::runtime_error("Sonus render-ahead clock did not synchronize");
}
}

void record_audio(const std::filesystem::path& path, uint32_t first_frame,
                  uint32_t frames, uint32_t fps, const std::filesystem::path& bank_path,
                  const std::filesystem::path& impact_path, const std::filesystem::path& sound_paths) {
    const auto impact = read_impact(impact_path);
    constexpr unsigned crowd_sources = 4;
    constexpr unsigned vehicle_sources = traffic_sources;
    std::array<Voice, crowd_sources + vehicle_sources + 1> voices{};
    const RecorderTimer timer;
    sonus::Options options;
    options.output = sonus::Output::Manual;
    if (!sonus::configure(options) || !audio::initialize()) {
        throw std::runtime_error("Cannot initialize Sonus manual output");
    }
    const EngineSession session;
    const auto device = sonus::manual_device();
    if (!device.system || device.sample_rate != sample_rate || !device.period_frames || !device.render_ahead_frames ||
        device.channels != 2) {
        throw std::runtime_error("Sonus must provide stereo 48 kHz manual output");
    }
    ReelBank bank(device.system, bank_path, sound_paths);
    const auto first_sample = sample_at(first_frame, fps);
    const auto phase = first_sample % (bar_seconds * sample_rate);
    const auto warmup_periods = 8 + (phase + device.period_frames - 1) / device.period_frames;
    const auto warmup = bank.load_frames() + warmup_periods * device.period_frames;
    wait_for_render_ahead(device, bank.load_frames());
    bank.start(first_sample, warmup);
    snd_when when{};
    when.kind = SND_WHEN_CLOCK_SAMPLE;
    when.value = warmup;
    for (unsigned i = 0; i < voices.size(); ++i) {
        const bool effects = i == voices.size()-1;
        const bool crowd = i < crowd_sources;
        const auto group = crowd ? i : i-crowd_sources;
        auto& voice = voices[i];
        const auto stem = crowd ? Stem::Crowd : effects ? Stem::Effects : Stem::Vehicle;
        voice = {stem, warmup, first_sample, group, effects ? &impact : nullptr};
        snd_synth_desc desc{};
        desc.callback = render_stem;
        desc.user = &voice;
        desc.channels = effects ? 2u : 1u;
        desc.mode = SND_SYNTH_LOW_LATENCY;
        desc.volume = 1.f;
        desc.bus = snd_hash_id(crowd ? "ReelAmbience" : "ReelEffects");
        if (!effects) desc.event_template = snd_hash_id(crowd ? "ReelPedestrian" : "ReelPassingVehicle");
        const auto emitter = crowd ? bank.crowd_emitter(group) :
                            effects ? snd_emitter_handle{} : bank.vehicle_emitter(group);
        if (!snd_play_synth(device.system, &desc, emitter, &when).value) {
            throw std::runtime_error("Cannot schedule Sonus synthesis");
        }
    }
    audio::update();
    std::vector<float> pcm(device.period_frames * device.channels);
    for (unsigned i = 0; i < warmup_periods; ++i) {
        if (!sonus::advance_output(1, pcm.data(), device.period_frames)) {
            throw std::runtime_error("Sonus warmup failed");
        }
    }
    Wave output(path, sample_at(first_frame + frames, fps) - first_sample);
    uint32_t cursor = device.period_frames;
    uint32_t clock = warmup;
    uint32_t written = 0;
    for (uint32_t ordinal = 1; ordinal <= frames; ++ordinal) {
        const auto target = sample_at(first_frame + ordinal, fps) - first_sample;
        while (written < target) {
            if (cursor == device.period_frames) {
                // Publish the untimed spatial and bus controls with a full
                // queue, while the mixer has no free block in which to race them.
                wait_for_render_ahead(device, clock);
                bank.update(first_sample, clock + device.render_ahead_frames, warmup, device.period_frames);
                audio::update();
                if (!sonus::advance_output(1, pcm.data(), device.period_frames)) {
                    throw std::runtime_error("Sonus capture failed");
                }
                cursor = 0;
                clock += device.period_frames;
            }
            const auto count = std::min(target - written, device.period_frames - cursor);
            output.write(pcm.data() + cursor * device.channels, count);
            cursor += count;
            written += count;
        }
    }
    output.finish();
}
}
