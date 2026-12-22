#pragma once
/// ergo_live_review_overlay: the live review UI drawn on top of the frame as an ergo_render IRenderLayer
/// (§5.1, for hosts that draw with ergo_render's FrameComposer).
///
/// - The UI is drawn with Tela's GPU backend (ergo_tela_layer's TelaLayer, the same path as Ergo Studio's
///   window), with Pictor's ui_widget shaders from Config::shader_dir (or RenderContext::shader_dir) and the
///   TrueType font of Config::font_path.
/// - EG-LR-8: the UI frame is prepared again only when ReviewUi::revision() or the viewport moved. The stroke
///   being drawn (ReviewUi::live_stroke()) is drawn directly as round dots with Pictor's UIRenderer, every
///   frame, without touching the UI frame.
/// - A missing font / shader directory, no Vulkan context or a Tela GPU renderer that cannot start hides the
///   UI (ReviewUi::hide) and keeps the reason as one line (error(), also written to stderr). The app goes on.
/// - Put the layer last in the last pass (or in its own LOAD pass after the scene) so it is on top. Captures
///   (OverlayCapture, overlay_capture.h) read the frame before that pass.
/// This header is C++17 and shows no Tela / Pictor type.

#include <cstdint>
#include <memory>
#include <string>

#include "ergo/render/render_layer.h"

namespace ergo::live_review {

class ReviewUi;

class ReviewOverlay final : public render::IRenderLayer {
public:
    /// `ui` outlives the layer.
    explicit ReviewOverlay(ReviewUi& ui);
    ~ReviewOverlay() override;

    ReviewOverlay(const ReviewOverlay&)            = delete;
    ReviewOverlay& operator=(const ReviewOverlay&) = delete;

    void initialize(render::RenderContext& ctx) override;
    void set_render_pass(VkRenderPass render_pass) override;
    void update(const render::FrameContext& frame) override;
    void record(VkCommandBuffer cmd, VkExtent2D extent) override;
    void shutdown() override;

    bool               ready() const;     ///< false once the UI was hidden for a drawing failure
    const std::string& error() const;     ///< one line: why the UI is not drawn
    std::uint64_t      prepares() const;  ///< how many times the UI frame was prepared (EG-LR-8)

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::live_review
