#pragma once
/// Swapchain bytes → the RGBA8 Image the live review takes (private to ergo_live_review_overlay).

#include <cstddef>
#include <cstdint>

#include "ergo/live_review/types.h"

namespace ergo::live_review::detail {

enum class SwapchainOrder { Bgra, Rgba, Unsupported };

/// The byte order of a swapchain format (VkFormat value): B8G8R8A8 / R8G8B8A8 (UNORM / SRGB) only.
SwapchainOrder swapchain_order(std::int32_t vk_format);

/// Top-down RGBA8 with alpha 255 (the frame is opaque) from `height` rows of `row_bytes` each.
Image image_from_swapchain(const std::uint8_t* data, int width, int height, std::size_t row_bytes,
                           SwapchainOrder order);

} // namespace ergo::live_review::detail
