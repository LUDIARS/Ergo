#pragma once
// 画面の絵 (RGBA) を、 圧縮なしの PNG にする。 画像ライブラリを増やさないための小さな道具。

#include <cstdint>
#include <string>
#include <vector>

namespace figure_stage {

std::string encode_png(const std::vector<std::uint8_t>& rgba, std::uint32_t width, std::uint32_t height);

}  // namespace figure_stage
