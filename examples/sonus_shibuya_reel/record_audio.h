#pragma once
#include <cstdint>
#include <filesystem>

namespace reel {
void record_audio(const std::filesystem::path& path, uint32_t first_frame,
                  uint32_t frames, uint32_t fps, const std::filesystem::path& bank,
                  const std::filesystem::path& impact = {},
                  const std::filesystem::path& sound_paths = {});
}
