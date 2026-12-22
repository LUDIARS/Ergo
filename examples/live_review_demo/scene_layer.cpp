// live_review_demo: the game layer and the two render passes.
#include "scene_layer.h"

#include <utility>

#include "ergo/render/render_context.h"
#include "pictor/surface/vulkan_context.h"

namespace lr_demo {

SceneLayer::SceneLayer(const ergo::ui_kit::UIContext& hud, std::string shader_dir)
    : hud_(hud), shader_dir_(std::move(shader_dir)) {}

void SceneLayer::set_frame(const ergo::ui_kit::Rect& player, float scale) {
    player_ = player;
    scale_  = scale > 0.0f ? scale : 1.0f;
}

void SceneLayer::initialize(ergo::render::RenderContext& ctx) {
    ctx_ = &ctx;
    if (!ctx.vk) error_ = "no Vulkan context";
}

void SceneLayer::set_render_pass(VkRenderPass render_pass) {
    if (!error_.empty() || !ctx_ || !ctx_->vk) return;
    renderer_ = std::make_unique<pictor::UIRenderer>();
    if (!renderer_->initialize(*ctx_->vk, shader_dir_, render_pass)) {
        error_ = "Pictor UIRenderer could not start (shaders in " + shader_dir_ + ")";
        renderer_.reset();
    }
}

void SceneLayer::update(const ergo::render::FrameContext&) {
    cmds_.clear();
    auto add = [&](const ergo::ui_kit::Rect& r, const ergo::ui_kit::Color& c, float radius, float opacity) {
        pictor::UIDrawCmd d;
        d.kind          = pictor::UIDrawKind::Rect;
        d.x             = r.x * scale_;
        d.y             = r.y * scale_;
        d.w             = r.w * scale_;
        d.h             = r.h * scale_;
        d.r             = c.r;
        d.g             = c.g;
        d.b             = c.b;
        d.a             = c.a;
        d.corner_radius = radius * scale_;
        d.opacity       = opacity;
        cmds_.push_back(d);
    };
    add(player_, ergo::ui_kit::Color{0.9f, 0.9f, 0.95f, 1.0f}, 8.0f, 1.0f);
    for (const auto& cmd : hud_.draw_list()) {
        if (cmd.kind != ergo::ui_kit::DrawKind::Rect) continue;  // the demo HUD is rectangles only
        add(cmd.rect, cmd.color, cmd.corner_radius, cmd.opacity);
    }
}

void SceneLayer::record(VkCommandBuffer cmd, VkExtent2D extent) {
    if (renderer_ && !cmds_.empty()) renderer_->record(cmd, extent, cmds_);
}

void SceneLayer::shutdown() {
    if (renderer_) renderer_->shutdown();
    renderer_.reset();
}

namespace {

VkRenderPass make_pass(VkDevice device, VkFormat format, VkAttachmentLoadOp load, VkImageLayout initial,
                       VkImageLayout final_layout) {
    VkAttachmentDescription color{};
    color.format         = format;
    color.samples        = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp         = load;
    color.storeOp        = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout  = initial;
    color.finalLayout    = final_layout;
    VkAttachmentReference ref{};
    ref.attachment = 0;
    ref.layout     = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkSubpassDescription sub{};
    sub.pipelineBindPoint    = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sub.colorAttachmentCount = 1;
    sub.pColorAttachments    = &ref;
    VkSubpassDependency dep{};
    dep.srcSubpass    = VK_SUBPASS_EXTERNAL;
    dep.dstSubpass    = 0;
    dep.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    dep.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep.dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    VkRenderPassCreateInfo info{};
    info.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
    info.attachmentCount = 1;
    info.pAttachments    = &color;
    info.subpassCount    = 1;
    info.pSubpasses      = &sub;
    info.dependencyCount = 1;
    info.pDependencies   = &dep;
    VkRenderPass pass    = VK_NULL_HANDLE;
    if (vkCreateRenderPass(device, &info, nullptr, &pass) != VK_SUCCESS) return VK_NULL_HANDLE;
    return pass;
}

} // namespace

DemoPasses create_demo_passes(VkDevice device, VkFormat format) {
    DemoPasses p;
    p.scene   = make_pass(device, format, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_IMAGE_LAYOUT_UNDEFINED,
                          VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    p.overlay = make_pass(device, format, VK_ATTACHMENT_LOAD_OP_LOAD, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                          VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    if (p.scene == VK_NULL_HANDLE || p.overlay == VK_NULL_HANDLE) destroy_demo_passes(device, p);
    return p;
}

void destroy_demo_passes(VkDevice device, DemoPasses& passes) {
    if (passes.scene != VK_NULL_HANDLE) vkDestroyRenderPass(device, passes.scene, nullptr);
    if (passes.overlay != VK_NULL_HANDLE) vkDestroyRenderPass(device, passes.overlay, nullptr);
    passes = {};
}

} // namespace lr_demo
