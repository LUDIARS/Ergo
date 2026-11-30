#pragma once
#include "timeline.h"
#include <charconv>
#include <stdexcept>
#include <string_view>

namespace reel {
inline uint32_t number(std::string_view text, uint32_t low, uint32_t high) {
    uint32_t value = 0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        value < low || value > high) {
        throw std::runtime_error("Invalid reel numeric argument");
    }
    return value;
}
struct FrameRange {
    uint32_t fps;
    uint32_t first;
    uint32_t count;
};
inline FrameRange frame_range(const char* rate, const char* start, const char* count) {
    const auto fps = number(rate, 1, 120);
    const auto first = number(start, 0, duration * fps - 1);
    return {fps, first, number(count, 1, duration * fps - first)};
}
}
