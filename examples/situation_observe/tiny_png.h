#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace harbor_walk {

/// A picture of palette colors, small enough to keep in the repository.
struct TinyImage {
    static constexpr int kWidth  = 32;
    static constexpr int kHeight = 18;

    std::vector<std::array<std::uint8_t, 3>> palette;
    std::vector<std::uint8_t>                pixels = std::vector<std::uint8_t>(kWidth * kHeight, 0);

    void fill(int x0, int y0, int x1, int y1, std::uint8_t color);
};

/// The picture as a PNG file (stored, not compressed: no image library is needed).
std::string encode_png(const TinyImage& image);

} // namespace harbor_walk
