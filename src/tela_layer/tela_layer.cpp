#include "ergo/tela_layer/tela_layer.h"

#include "ergo/render/render_context.h"
#include "pictor/surface/vulkan_context.h"

#include <tela/gpu_renderer.hpp>
#include <tela/runtime.hpp>

#include <exception>
#include <utility>

namespace ergo::tela_layer {

struct TelaLayer::Gpu {
    std::unique_ptr<::tela::GpuRenderer> renderer;
    ::tela::GpuReveal                    reveal;
};

TelaLayer::TelaLayer(::tela::Runtime& runtime, std::string font_path, std::string shader_dir)
    : runtime_(runtime),
      font_path_(std::move(font_path)),
      shader_dir_(std::move(shader_dir)),
      gpu_(std::make_unique<Gpu>()) {}

TelaLayer::~TelaLayer() { shutdown(); }

bool TelaLayer::animating() const { return gpu_->reveal.active(); }

void TelaLayer::advance(float seconds) { gpu_->reveal.advance(seconds); }

void TelaLayer::reveal(const std::string& region, bool reduced) {
    region_ = region;
    gpu_->reveal.begin(reduced);
}

void TelaLayer::initialize(render::RenderContext& ctx) {
    ctx_ = &ctx;
    if (!ctx.vk) error_ = "no Vulkan context";
}

void TelaLayer::set_render_pass(VkRenderPass render_pass) {
    if (!error_.empty() || !ctx_ || !ctx_->vk) return;
    gpu_->renderer.reset();   // a new pass (swapchain recreated) needs a new pipeline
    try {
        ::tela::GpuTarget target{*ctx_->vk, render_pass, ctx_->vk->swapchain_format(), shader_dir_};
        gpu_->renderer = std::make_unique<::tela::GpuRenderer>(target, font_path_);
        prepare_requested_ = true;
        runtime_.text_measure(gpu_->renderer->measure());   // carets land where the glyphs are
    } catch (const std::exception& e) {
        error_ = std::string("Tela GPU renderer could not start: ") + e.what();
    }
}

void TelaLayer::update(const render::FrameContext&) {
    if (!gpu_->renderer) return;
    if (!prepare_each_frame_ && !prepare_requested_ && !gpu_->reveal.active()) {
        changed_ = false;
        return;
    }
    prepare_requested_ = false;
    ::tela::GpuQuad overlay{};
    if (gpu_->reveal.active()) {
        for (const auto& placed : runtime_.elements()) {
            if (placed.element.id != region_) continue;
            overlay.rect = ::tela::gpu_clip(::tela::intersect(placed.bounds, placed.clip), runtime_.viewport().dpi_scale);
            overlay.clip = overlay.rect;
            overlay.color = runtime_.theme().panel;
            overlay.color.a = gpu_->reveal.alpha();
            break;
        }
    }
    changed_ = gpu_->renderer->prepare(runtime_, overlay);
}

void TelaLayer::record(VkCommandBuffer cmd, VkExtent2D extent) {
    if (gpu_->renderer) gpu_->renderer->record(cmd, extent);
}

void TelaLayer::shutdown() {
    if (gpu_->renderer) runtime_.text_measure(::tela::approximate_text_width);
    gpu_->renderer.reset();
}

} // namespace ergo::tela_layer
