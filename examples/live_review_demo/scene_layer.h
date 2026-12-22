#pragma once
// live_review_demo: the "game" layer — the HUD's rectangles and the player drawn with Pictor's UIRenderer.

#include <memory>
#include <string>
#include <vector>

#include "ergo/render/render_layer.h"
#include "ergo/ui_kit/ui_kit.h"
#include "pictor/ui/ui_renderer.h"

namespace lr_demo {

class SceneLayer final : public ergo::render::IRenderLayer {
public:
    /// `hud` outlives the layer. `shader_dir` holds Pictor's ui_widget shaders.
    SceneLayer(const ergo::ui_kit::UIContext& hud, std::string shader_dir);

    /// What to draw this frame: the player's rect and the logical → physical scale.
    void set_frame(const ergo::ui_kit::Rect& player, float scale);
    const std::string& error() const { return error_; }

    void initialize(ergo::render::RenderContext& ctx) override;
    void set_render_pass(VkRenderPass render_pass) override;
    void update(const ergo::render::FrameContext& frame) override;
    void record(VkCommandBuffer cmd, VkExtent2D extent) override;
    void shutdown() override;

private:
    const ergo::ui_kit::UIContext&      hud_;
    std::string                         shader_dir_;
    ergo::render::RenderContext*        ctx_ = nullptr;
    std::unique_ptr<pictor::UIRenderer> renderer_;
    std::vector<pictor::UIDrawCmd>      cmds_;
    ergo::ui_kit::Rect                  player_;
    float                               scale_ = 1.0f;
    std::string                         error_;
};

/// The demo's two passes on the swapchain format: the scene (clear, ends in COLOR_ATTACHMENT_OPTIMAL so the
/// capture can read it) and the overlay (load, ends in PRESENT_SRC). Compatible with Pictor's default
/// framebuffers. Null handles on failure.
struct DemoPasses {
    VkRenderPass scene   = VK_NULL_HANDLE;
    VkRenderPass overlay = VK_NULL_HANDLE;
};
DemoPasses create_demo_passes(VkDevice device, VkFormat format);
void       destroy_demo_passes(VkDevice device, DemoPasses& passes);

} // namespace lr_demo
