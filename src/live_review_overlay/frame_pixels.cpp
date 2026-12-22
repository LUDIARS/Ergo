/// Swapchain bytes → RGBA8 Image.
#include "frame_pixels.h"

namespace ergo::live_review::detail {

namespace {
// VkFormat values (vulkan_core.h), kept here so this file needs no Vulkan header.
constexpr std::int32_t kR8G8B8A8Unorm = 37;
constexpr std::int32_t kR8G8B8A8Srgb  = 43;
constexpr std::int32_t kB8G8R8A8Unorm = 44;
constexpr std::int32_t kB8G8R8A8Srgb  = 50;
} // namespace

SwapchainOrder swapchain_order(std::int32_t vk_format) {
    switch (vk_format) {
        case kB8G8R8A8Unorm:
        case kB8G8R8A8Srgb: return SwapchainOrder::Bgra;
        case kR8G8B8A8Unorm:
        case kR8G8B8A8Srgb: return SwapchainOrder::Rgba;
        default: return SwapchainOrder::Unsupported;
    }
}

Image image_from_swapchain(const std::uint8_t* data, int width, int height, std::size_t row_bytes,
                           SwapchainOrder order) {
    Image img;
    if (!data || width <= 0 || height <= 0 || order == SwapchainOrder::Unsupported ||
        row_bytes < static_cast<std::size_t>(width) * 4) {
        return img;
    }
    img.width  = width;
    img.height = height;
    img.rgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    const bool swap = order == SwapchainOrder::Bgra;
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* src = data + static_cast<std::size_t>(y) * row_bytes;
        std::uint8_t*       dst = img.rgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4;
        for (int x = 0; x < width; ++x) {
            const std::uint8_t* s = src + static_cast<std::size_t>(x) * 4;
            std::uint8_t*       d = dst + static_cast<std::size_t>(x) * 4;
            d[0] = swap ? s[2] : s[0];
            d[1] = s[1];
            d[2] = swap ? s[0] : s[2];
            d[3] = 255;
        }
    }
    return img;
}

} // namespace ergo::live_review::detail
