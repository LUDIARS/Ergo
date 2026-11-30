#include "frame_range.h"
#include "record_audio.h"
#include <iostream>

int main(int argc, char** argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--cues") {
            for (const auto& cue : reel::cues) {
                std::cout << cue.second << '\n';
            }
            return 0;
        }
        if (argc < 6 || argc > 8) {
            throw std::runtime_error("Usage: ergo_example_shibuya_audio OUTPUT FPS FIRST COUNT BANK [IMPACT_PCM [SOUND_PATHS]]");
        }
        const auto frames = reel::frame_range(argv[2], argv[3], argv[4]);
        const auto impact = argc >= 7 ? std::filesystem::u8path(argv[6]) : std::filesystem::path{};
        const auto sound_paths = argc == 8 ? std::filesystem::u8path(argv[7]) : std::filesystem::path{};
        reel::record_audio(std::filesystem::u8path(argv[1]), frames.first, frames.count, frames.fps,
                           std::filesystem::u8path(argv[5]), impact, sound_paths);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
