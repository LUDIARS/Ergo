#include "reel_bank.h"
#include "timeline.h"
#include "ergo/audio/audio_engine.h"
#include "ergo/audio/sonus_manual.h"
#include "ergo/audio/sonus_options.h"
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace reel {
namespace {
const char* states[]{"Day", "Dusk", "Rain", "Night"};
const char* music_events[]{"MusicDay", "MusicDusk", "MusicRain", "MusicNight"};
void require(snd_result result, const char* message) {
    if (result != SND_OK) throw std::runtime_error(message);
}
}

ReelBank::ReelBank(snd_system* system, const std::filesystem::path& path,
                   const std::filesystem::path& sound_paths) : system_(system) {
    if (sound_paths.empty()) {
        for (size_t i = 0; i < paths_.size(); ++i) {
            const float z = -12.f - 1.6f*static_cast<float>(i);
            paths_[i] = {{-25.f, 0.f, z}, {-63.f, 0.f, z-12}, 1.f};
        }
        paths_[8] = {{20,0,8}, {-45,0,-29}, 8};
        paths_[9] = {{-63,0,-31}, {18,0,13}, 6};
    } else {
        if (std::filesystem::file_size(sound_paths) > 4096) throw std::runtime_error("Street paths are too large");
        std::ifstream stream(sound_paths);
        for (auto& route : paths_) {
            for (auto* p : {&route.start, &route.end}) {
                for (auto& coordinate : *p) {
                    if (!(stream >> coordinate) || !std::isfinite(coordinate) || std::abs(coordinate) > 10000) {
                        throw std::runtime_error("Invalid street position");
                    }
                }
            }
            if (!(stream >> route.speed) || !(route.speed > 0 && route.speed < 10)) {
                throw std::runtime_error("Invalid street speed");
            }
        }
        stream >> std::ws;
        if (!stream.eof()) throw std::runtime_error("Unexpected street path data");
    }
    const auto root = std::filesystem::current_path();
    const auto relative = std::filesystem::absolute(path).lexically_relative(root);
    if (relative.empty() || *relative.begin() == "..") {
        throw std::runtime_error("Sonus bank must be beneath the recorder working directory");
    }
    const auto utf8 = relative.generic_u8string();
    bank_ = snd_load_bank_async(system_, reinterpret_cast<const char*>(utf8.c_str()));
    if (!bank_.value) throw std::runtime_error("Cannot request Sonus reel bank");
    const auto period = ergo::audio::sonus::manual_device().period_frames;
    constexpr uint32_t preroll_periods = 512;
    const uint32_t preroll_frames = preroll_periods * period;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    for (;;) {
        ergo::audio::update();
        const auto state = snd_get_bank_state(system_, bank_);
        if (state == SND_BANK_STATE_LOADED) break;
        if (state == SND_BANK_STATE_FAILED || load_frames_ == preroll_frames ||
            std::chrono::steady_clock::now() >= deadline) {
            throw std::runtime_error("Sonus reel bank failed to load");
        }
        if (!ergo::audio::sonus::advance_output(1)) {
            throw std::runtime_error("Cannot advance Sonus while loading the bank");
        }
        load_frames_ += period;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // Bank I/O finishes on a worker. Pad to a fixed device clock before any
    // musical or procedural playback so I/O timing cannot vary the PCM.
    while (load_frames_ < preroll_frames) {
        if (!ergo::audio::sonus::advance_output(1)) {
            throw std::runtime_error("Cannot align the Sonus recorder clock");
        }
        load_frames_ += period;
    }
    snd_phys_desc desc;
    snd_phys_desc_init(&desc);
    desc.bank = bank_;
    desc.table = snd_hash_id("ReelSurfaces");
    require(snd_phys_create(system_, &desc, nullptr, &physics_), "Cannot create Sonus material table");
}

ReelBank::~ReelBank() { snd_phys_destroy(physics_); }

void ReelBank::start(uint32_t first_sample, uint32_t warmup) {
    const auto scene = cue_at(static_cast<double>(first_sample) / sample_rate);
    snd_when when{};
    when.kind = SND_WHEN_CLOCK_SAMPLE;
    when.value = warmup - first_sample % (bar_seconds * sample_rate);
    music_ = snd_play(system_, snd_hash_id(music_events[cues[scene].music]), {}, &when);
    if (!music_.value) throw std::runtime_error("Cannot schedule Sonus music");
    next_cue_ = scene + 1;
    for (auto& foot : feet_) {
        foot = snd_create_emitter(system_);
        if (!foot.value) throw std::runtime_error("Cannot create Sonus footstep emitter");
    }
    for (auto& vehicle : vehicles_) {
        vehicle = snd_create_emitter(system_);
        if (!vehicle.value) throw std::runtime_error("Cannot create Sonus vehicle emitter");
    }
}

void ReelBank::update(uint32_t first_sample, uint32_t clock, uint32_t warmup, uint32_t period) {
    if (clock < warmup) return;
    const uint32_t sample = first_sample + clock - warmup;
    const auto time = static_cast<double>(sample) / sample_rate;
    const auto scene = cue_at(time);
    if (next_cue_ < cues.size() && cues[next_cue_].second * sample_rate <= sample + period * 4) {
        const auto next = cues[next_cue_].music;
        if (next != cues[next_cue_ - 1].music) {
            snd_when when{};
            when.kind = SND_WHEN_CLOCK_SAMPLE;
            when.value = warmup + cues[next_cue_].second * sample_rate - first_sample;
            require(snd_set_music_state(system_, music_, snd_hash_id(states[next]), &when),
                    "Cannot transition Sonus music");
            std::cout << "Music " << states[next] << " at sample "
                      << cues[next_cue_].second * sample_rate << '\n';
        }
        ++next_cue_;
    }
    const auto density = transition(time, scene, &Cue::crowd);
    const auto rain = transition(time, scene, &Cue::rain);
    require(snd_set_bus_volume(system_, snd_hash_id("ReelMusic"), 1.f - .28f * density,
                               static_cast<float>(period) / sample_rate),
            "Cannot update Sonus mix");
    snd_listener_desc listener{};
    const auto eye = camera_position(time);
    listener.position = {eye[0], eye[1], eye[2]};
    listener.forward = {-.789f, 0, -.614f};
    listener.up = {0, 1, 0};
    listener.enabled = 1;
    require(snd_set_listener(system_, 0, &listener), "Cannot update Sonus listener");
    for (uint32_t i = 0; i < paths_.size(); ++i) {
        const auto& path = paths_[i];
        const float dx = path.end[0]-path.start[0];
        const float dz = path.end[2]-path.start[2];
        const float length = std::max(3.f, std::sqrt(dx*dx + dz*dz));
        const bool pedestrian = i < feet_.size();
        const auto phase = pedestrian ? i * 3 : 28 + i - feet_.size();
        const auto travel = static_cast<float>(std::fmod(time * path.speed / length + phase * .137, 1.0));
        const snd_vec3 position{path.start[0] + travel*dx,
                               path.start[1] + travel*(path.end[1]-path.start[1]),
                               path.start[2] + travel*dz};
        const snd_vec3 velocity{dx*path.speed/length, (path.end[1]-path.start[1])*path.speed/length,
                                dz*path.speed/length};
        const auto emitter = pedestrian ? feet_[i] : vehicles_[i-feet_.size()];
        require(snd_set_transform(system_, emitter, &position, nullptr, &velocity),
                "Cannot update Sonus street position");
        if (!pedestrian) continue;
        const uint32_t step = 22600 + i * 1033;
        const uint32_t step_phase = (sample + i * 6517) % step;
        if (step_phase >= period || i >= feet_.size() * density) continue;
        snd_surface_weight weights[2]{};
        weights[0].material = static_cast<uint16_t>(scene == 1 ? 1 : 0);
        weights[0].weight = 1.f-rain;
        weights[1].material = 2;
        weights[1].weight = rain;
        require(snd_phys_play_footstep(physics_, feet_[i], 0, weights, 2, SND_MOTION_WALK),
                "Cannot queue Sonus footstep");
    }
}
}
