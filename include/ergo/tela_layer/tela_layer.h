#pragma once
/// ergo_tela_layer: an ergo_render layer that draws one tela::Runtime with Tela's GPU backend
/// (Tela::Gpu GpuRenderer on Pictor's UIRenderer, SPEC-TL-GPU; spec/module/tela_layer.md). The window
/// keeps GLFW, the swapchain and the frame loop; this layer prepares the frame in update() (outside the
/// render pass) and records it in record(). Used by Ergo Studio's window and ergo_live_review_overlay.
/// This header names tela::Runtime only as a declaration, so it needs no Tela header (and no C++20);
/// the caller that builds the Runtime includes <tela/runtime.hpp> itself.
#include "ergo/render/render_layer.h"

#include <memory>
#include <string>

namespace tela {
class Runtime;
} // namespace tela

namespace ergo::tela_layer {

class TelaLayer final : public render::IRenderLayer {
public:
    /// `runtime` outlives the layer. `font_path` is a TrueType / OpenType file;
    /// `shader_dir` holds Pictor's ui_widget.vert.spv / ui_widget.frag.spv.
    TelaLayer(::tela::Runtime& runtime, std::string font_path, std::string shader_dir);
    ~TelaLayer() override;

    TelaLayer(const TelaLayer&)            = delete;
    TelaLayer& operator=(const TelaLayer&) = delete;

    /// Empty when ready; otherwise why the UI cannot be drawn.
    const std::string& error() const { return error_; }
    /// True when the last update() prepared a frame different from the one before.
    bool changed() const { return changed_; }
    /// False makes update() keep the frame prepared last (the host knows nothing changed). Default true.
    void set_prepare_each_frame(bool on) { prepare_each_frame_ = on; }
    /// The next update() prepares the frame even when set_prepare_each_frame(false).
    void request_prepare() { prepare_requested_ = true; }
    /// Studio's reveal (GpuReveal); the live review does not use it.
    bool animating() const;
    void advance(float seconds);
    void reveal(const std::string& region, bool reduced);

    void initialize(render::RenderContext& ctx) override;
    void set_render_pass(VkRenderPass render_pass) override;
    void update(const render::FrameContext& frame) override;
    void record(VkCommandBuffer cmd, VkExtent2D extent) override;
    void shutdown() override;

private:
    struct Gpu;   // Tela's GPU renderer and the reveal (tela_layer.cpp)

    ::tela::Runtime&       runtime_;
    std::string            font_path_;
    std::string            shader_dir_;
    render::RenderContext* ctx_ = nullptr;
    std::unique_ptr<Gpu>   gpu_;
    std::string            error_;
    bool                   changed_ = false;
    std::string            region_;
    bool                   prepare_each_frame_ = true;
    bool                   prepare_requested_  = true;
};

} // namespace ergo::tela_layer
