#pragma once

#include "ergo/atlas/atlas.h"

namespace ergo::atlas::detail {

Result failure(Error error, const std::string& message);
Result validate(const Input& input, const Options& options);
Result pack_textures(const Input& input, const Options& options, Output& output);
Result make_batches(const Input& input, Output& output);
Color decode(Pixel pixel, Semantic semantic);
Pixel encode(Color color, Semantic semantic);
float wrap_coordinate(float value, Wrap wrap);
std::uint32_t wrap_index(std::int64_t value, std::uint32_t size, Wrap wrap);

} // namespace ergo::atlas::detail
