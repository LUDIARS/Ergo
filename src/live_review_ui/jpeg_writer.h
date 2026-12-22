#pragma once
// A baseline JPEG writer (sequential DCT, Huffman, 8-bit, YCbCr 4:4:4, JFIF) for the shot image (§6.3).
// Small and dependency-free so `_ui` vendors no image library.

#include <cstdint>
#include <optional>
#include <vector>

namespace ergo::live_review::jpeg {

/// Encodes a top-down RGBA8 image (alpha ignored). `quality` is clamped to 1..100 and scales the Annex K
/// quantization tables the IJG way. nullopt when the size is not 1..65535 on each side or `rgba` does not
/// hold width × height × 4 bytes.
std::optional<std::vector<std::uint8_t>> encode_baseline(int width, int height, const std::vector<std::uint8_t>& rgba,
                                                         int quality);

} // namespace ergo::live_review::jpeg
