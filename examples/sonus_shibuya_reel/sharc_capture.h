#pragma once
#include "frame_range.h"
#include <filesystem>

namespace reel {
void capture_video(const std::filesystem::path& city, const std::filesystem::path& output,
                   uint32_t width, uint32_t height, FrameRange range,
                   const std::filesystem::path& sound_paths);
}
