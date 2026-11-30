#pragma once
#include <cstdint>
#include <filesystem>
#include <fstream>

namespace reel {
class Wave {
public:
    Wave(const std::filesystem::path& path, uint32_t frames);
    void write(const float* pcm, uint32_t frames);
    void finish();
private:
    std::ofstream output_;
    uint32_t remaining_;
};
}
