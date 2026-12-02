#pragma once
#include "street_motion.h"
#include <snd/sonus.h>
#include <array>
#include <filesystem>

namespace reel {
class ReelBank {
public:
    ReelBank(snd_system* system, const std::filesystem::path& path, const std::filesystem::path& sound_paths);
    ReelBank(const ReelBank&) = delete;
    ReelBank& operator=(const ReelBank&) = delete;
    void start(uint32_t first_sample, uint32_t warmup);
    void update(uint32_t first_sample, uint32_t clock, uint32_t warmup, uint32_t period);
    snd_emitter_handle crowd_emitter(size_t index) const { return feet_.at(index * 2); }
    snd_emitter_handle vehicle_emitter(size_t index) const { return vehicles_.at(index); }
    uint32_t load_frames() const { return load_frames_; }
private:
    snd_system* system_;
    snd_bank_handle bank_{};
    snd_playback_handle music_{};
    std::array<snd_emitter_handle, foot_sources> feet_{};
    std::array<snd_emitter_handle, traffic_sources> vehicles_{};
    std::array<StreetRoute, foot_sources + traffic_sources> paths_{};
    uint32_t load_frames_ = 0;
    unsigned next_cue_ = 0;
};
}
