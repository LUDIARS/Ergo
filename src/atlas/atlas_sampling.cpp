#include "atlas_detail.h"

#include <algorithm>
#include <cmath>

namespace ergo::atlas::detail {
namespace {

float linear_from_srgb(float value) {
    return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}

float srgb_from_linear(float value) {
    return value <= 0.0031308f ? 12.92f * value : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
}

bool is_srgb(Semantic semantic) {
    return semantic == Semantic::BaseColor || semantic == Semantic::Emission;
}

} // namespace

Color decode(Pixel pixel, Semantic semantic) {
    Color color{};
    for (std::size_t channel = 0; channel < color.size(); ++channel) {
        color[channel] = pixel[channel] / 255.0f;
        if (channel < 3 && is_srgb(semantic)) color[channel] = linear_from_srgb(color[channel]);
    }
    return color;
}

Pixel encode(Color color, Semantic semantic) {
    if (semantic == Semantic::Normal) {
        const float x = color[0] * 2 - 1;
        const float y = color[1] * 2 - 1;
        const float z = color[2] * 2 - 1;
        const float norm = std::sqrt(x * x + y * y + z * z);
        if (norm > 1e-6f) {
            color[0] = 0.5f * (x / norm + 1);
            color[1] = 0.5f * (y / norm + 1);
            color[2] = 0.5f * (z / norm + 1);
        } else {
            color[0] = color[1] = 0.5f;
            color[2] = 1;
        }
    }
    Pixel pixel{};
    for (std::size_t channel = 0; channel < pixel.size(); ++channel) {
        float value = std::clamp(color[channel], 0.0f, 1.0f);
        if (channel < 3 && is_srgb(semantic)) value = srgb_from_linear(value);
        pixel[channel] = static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255));
    }
    return pixel;
}

float wrap_coordinate(float value, Wrap wrap) {
    if (wrap == Wrap::Clamp) return std::clamp(value, 0.0f, 1.0f);
    if (wrap == Wrap::Repeat) return value - std::floor(value);
    float position = std::fmod(value, 2.0f);
    if (position < 0) position += 2;
    return position <= 1 ? position : 2 - position;
}

std::uint32_t wrap_index(std::int64_t value, std::uint32_t size, Wrap wrap) {
    const auto n = static_cast<std::int64_t>(size);
    if (wrap == Wrap::Clamp) return static_cast<std::uint32_t>(std::clamp(value, std::int64_t{0}, n - 1));
    const auto period = wrap == Wrap::Repeat ? n : 2 * n;
    auto p = value % period;
    if (p < 0) p += period;
    if (wrap == Wrap::Mirror && p >= n) p = period - 1 - p;
    return static_cast<std::uint32_t>(p);
}

} // namespace ergo::atlas::detail

namespace ergo::atlas {

bool sample(const Output& output, std::size_t binding_index, std::size_t level,
            float u, float v, Color& color) {
    if (binding_index >= output.bindings.size() || !std::isfinite(u) || !std::isfinite(v))
        return false;
    const auto& binding = output.bindings[binding_index];
    if (level >= binding.levels.size()) return false;
    const auto& tile = binding.levels[level];
    if (tile.page >= output.pages.size() || !tile.width || !tile.height) return false;
    const auto& page = output.pages[tile.page];
    if (page.semantic != binding.semantic ||
        static_cast<std::uint64_t>(page.width) * page.height != page.pixels.size() ||
        tile.x < 1 || tile.y < 1 ||
        static_cast<std::uint64_t>(tile.x) + tile.width >= page.width ||
        static_cast<std::uint64_t>(tile.y) + tile.height >= page.height) return false;

    const float sx = detail::wrap_coordinate(u, binding.wrap_u) * tile.width - 0.5f;
    const float sy = detail::wrap_coordinate(v, binding.wrap_v) * tile.height - 0.5f;
    const auto x = static_cast<std::int64_t>(std::floor(sx));
    const auto y = static_cast<std::int64_t>(std::floor(sy));
    const float fx = sx - static_cast<float>(x);
    const float fy = sy - static_cast<float>(y);
    color = {};
    for (std::int64_t dy = 0; dy < 2; ++dy) {
        for (std::int64_t dx = 0; dx < 2; ++dx) {
            const auto px = static_cast<std::size_t>(tile.x + x + dx);
            const auto py = static_cast<std::size_t>(tile.y + y + dy);
            const float weight = (dx ? fx : 1 - fx) * (dy ? fy : 1 - fy);
            const auto value = detail::decode(page.pixels[py * page.width + px], page.semantic);
            for (std::size_t c = 0; c < color.size(); ++c) color[c] += weight * value[c];
        }
    }
    return true;
}

} // namespace ergo::atlas
