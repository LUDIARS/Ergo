#pragma once
/// ergo_live_review_overlay: IFrameCapture for FrameComposer hosts (§5.2).
///
/// The frame is read before the overlay's pass (so the live review UI is not in it), in the inter-pass hook
/// FrameComposer runs right before that pass begins, and handed over after present — the same request →
/// consume → publish order as ergo::render::ScreenshotBridge, but asynchronous: request() returns at once and
/// `done` is called on the render thread (the Session takes it in its next tick()).
///
/// Preconditions the host guarantees:
/// - the overlay is in its own pass after the scene pass (`overlay_pass_index` >= 1);
/// - the pass before it leaves the swapchain image in `CaptureOptions::layout_before_overlay` and the overlay
///   pass starts from that layout (LOAD);
/// - the swapchain images allow transfer reads (pictor::VulkanConfig::enable_swapchain_transfer_src = true;
///   state it with CaptureOptions::swapchain_transfer_src, otherwise every request fails at once).
/// Only B8G8R8A8 / R8G8B8A8 swapchains are read; others fail the request. Reading waits for the graphics queue
/// once per capture (a capture is a user action, not every frame).

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "ergo/live_review/providers.h"
#include "ergo/render/vk_fwd.h"

namespace ergo::render {
class FrameComposer;
struct RenderContext;
struct FrameContext;
} // namespace ergo::render

namespace ergo::live_review {

struct CaptureOptions {
    bool          swapchain_transfer_src = false;
    VkImageLayout layout_before_overlay  = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
};

class OverlayCapture final : public IFrameCapture {
public:
    /// `ctx` outlives the capture.
    OverlayCapture(render::RenderContext& ctx, CaptureOptions options);
    ~OverlayCapture() override;

    OverlayCapture(const OverlayCapture&)            = delete;
    OverlayCapture& operator=(const OverlayCapture&) = delete;

    void request(std::function<void(std::optional<Image>)> done) override;

    /// Sets the composer's pre-pass hook of `overlay_pass_index` and its post-present hook to this capture
    /// (replacing hooks set there before). Hosts that already use those hooks call the two below from theirs.
    void install(render::FrameComposer& composer, std::size_t overlay_pass_index);

    /// In the pre-pass hook of the overlay pass: records the copy of the swapchain image when asked.
    void record_copy(VkCommandBuffer cmd, std::uint32_t image_index);
    /// In the post-present hook: hands the recorded frame to the waiting requests.
    void deliver();

    /// Fails the waiting requests and frees the read buffer (before the Vulkan device goes away).
    void shutdown();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::live_review
