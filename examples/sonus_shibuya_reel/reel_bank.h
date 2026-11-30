#pragma once
#include "camera_route.h"
#include <snd/physics.h>
#include <array>
#include <filesystem>

namespace reel {
class ReelBank {
public:
    ReelBank(snd_system* system, const std::filesystem::path& path, const std::filesystem::path& sound_paths);
    ~ReelBank();
    ReelBank(const ReelBank&) = delete;
    ReelBank& operator=(const ReelBank&) = delete;
    void start(uint32_t first_sample, uint32_t warmup);
    void update(uint32_t first_sample, uint32_t clock, uint32_t warmup, uint32_t period);
    snd_emitter_handle crowd_emitter(size_t index) const { return feet_.at(index * 2); }
    snd_emitter_handle vehicle_emitter(size_t index) const { return vehicles_.at(index); }
    uint32_t load_frames() const { return load_frames_; }
private:
    struct Footpath { Point3 start, end; float speed; };
    snd_system* system_;
    snd_bank_handle bank_{};
    snd_phys* physics_ = nullptr;
    snd_playback_handle music_{};
    std::array<snd_emitter_handle, 8> feet_{};
    std::array<snd_emitter_handle, 2> vehicles_{};
    std::array<Footpath, 10> paths_{};
    uint32_t load_frames_ = 0;
    unsigned next_cue_ = 0;
};
}
