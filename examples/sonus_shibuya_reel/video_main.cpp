#include "sharc_capture.h"
#include <filesystem>
#include <iostream>

namespace {
// Arguments are UTF-8 (u8path is deprecated in C++20).
std::filesystem::path utf8_path(const char* text) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(text));
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 9) {
            throw std::runtime_error("Usage: ergo_example_shibuya_video CITY_LIST RGB WIDTH HEIGHT FPS FIRST COUNT SOUND_PATHS");
        }
        const auto width = reel::number(argv[3], 64, 1920);
        const auto height = reel::number(argv[4], 64, 1080);
        reel::capture_video(utf8_path(argv[1]), utf8_path(argv[2]),
                            width, height, reel::frame_range(argv[5], argv[6], argv[7]),
                            utf8_path(argv[8]));
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
