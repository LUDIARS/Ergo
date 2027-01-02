#include "ergo/figure/figure_layer.h"

#include "ergo/render/render_context.h"
#include "pictor/surface/vulkan_context.h"

#include <array>
#include <chrono>
#include <cstring>
#include <utility>

namespace ergo::figure {
namespace {

constexpr char kOverlayVertex[] = R"(#version 450
void main(){
  vec2 p=vec2((gl_VertexIndex<<1)&2,gl_VertexIndex&2);
  gl_Position=vec4(p*2.-1.,0.,1.);
}
)";
// 体の絵は「画面の色 x 透明度」。 ホストの描き先が線形の色を待つなら、 ここで戻す。
constexpr char kOverlayFragment[] = R"(#version 450
layout(set=0,binding=0) uniform sampler2D color;
layout(set=0,binding=1) uniform sampler2DMS depth;
layout(push_constant) uniform Push{int linearTarget;};
layout(location=0) out vec4 outColor;
void main(){
  ivec2 p=ivec2(gl_FragCoord.xy);
  vec4 c=texelFetch(color,p,0);
  if(c.a<=0.)discard;
  if(linearTarget!=0){
    vec3 s=min(c.rgb/c.a,vec3(1.));
    c.rgb=mix(s/12.92,pow((s+.055)/1.055,vec3(2.4)),step(.04045,s))*c.a;
  }
  float z=1.;
  for(int i=0;i<4;++i)z=min(z,texelFetch(depth,p,i).r);
  gl_FragDepth=z;
  outColor=c;
}
)";

bool is_srgb(VkFormat f) { return f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_R8G8B8A8_SRGB || f == VK_FORMAT_A8B8G8R8_SRGB_PACK32; }

double now_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string listed(const char* head, const std::vector<std::string>& names) {
    if (names.empty()) return {};
    std::string s = head;
    for (std::size_t i = 0; i < names.size(); ++i) s += (i ? "、 " : "") + names[i];
    return s;
}

}  // namespace

FigureLayer::FigureLayer(FigureLayerConfig config)
    : config_(std::move(config)), shaders_(config_.shader_cache, config_.glslc) {}

FigureLayer::~FigureLayer() { shutdown(); }

void FigureLayer::say(const std::string& message, bool error) {
    message_ = message;
    failed_  = error;
    if (on_message) on_message(message, error);
}

void FigureLayer::watch(const std::string& path, const std::string& prefix) {
    watch_     = FigureWatch(path, prefix);
    next_look_ = 0;
}

void FigureLayer::play(const std::string& clip) {
    clip_ = clip;
    time_ = 0;
}

FigureLayer::Loaded FigureLayer::read(const std::string& path) {
    Loaded r;
    r.path   = path;
    r.figure = std::make_shared<Figure>();
    if (!load_figure(path, *r.figure, r.error) || !shaders_.compile(FigureRenderer::shader_requests(*r.figure), r.spirv, r.error)) r.figure.reset();
    return r;
}

bool FigureLayer::take(Loaded&& l) {
    std::string error = l.error;
    if (!l.figure || !renderer_.set_figure(l.figure, l.spirv, error)) {
        say("読めないので、 今の見た目のまま続ける: " + l.path + " (" + error + ")", true);
        return false;
    }
    ++revision_;
    say("入れ替えた: " + l.path + listed("。 反映されない物: ", l.figure->skipped) + listed("。 知らない項目: ", l.figure->unknown), false);
    return true;
}

bool FigureLayer::load_now(const std::string& path) { return take(read(path)); }

void FigureLayer::initialize(render::RenderContext& ctx) {
    if (!ctx.vk || !ctx.vk->device()) { say("Vulkan の用意ができていない", true); return; }
    device_ = {ctx.vk->physical_device(), ctx.vk->device(), ctx.vk->graphics_queue(), ctx.vk->queue_family(), ctx.vk->frames_in_flight() + 1};
    linear_target_ = is_srgb(ctx.vk->swapchain_format());
    std::string error;
    ready_ = renderer_.initialize(device_, error);
    if (!ready_) say(error, true);
}

void FigureLayer::set_render_pass(VkRenderPass pass) {
    if (ready_ && !make_overlay(pass)) ready_ = false;
}

bool FigureLayer::make_overlay(VkRenderPass pass) {
    std::vector<std::vector<std::uint32_t>> spirv;
    std::string error;
    if (!shaders_.compile({{ShaderStage::Vertex, kOverlayVertex}, {ShaderStage::Fragment, kOverlayFragment}}, spirv, error)) { say(error, true); return false; }
    const VkDevice d = device_.device;
    const VkDescriptorSetLayoutBinding b[] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr},
                                              {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr}};
    VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    sl.bindingCount = 2;
    sl.pBindings    = b;
    const VkPushConstantRange push{VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = pl.pushConstantRangeCount = 1;
    pl.pSetLayouts         = &set_layout_;
    pl.pPushConstantRanges = &push;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 2};
    VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pi.maxSets = pi.poolSizeCount = 1;
    pi.pPoolSizes = &size;
    VkSamplerCreateInfo si{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    bool ok = vkCreateDescriptorSetLayout(d, &sl, nullptr, &set_layout_) == VK_SUCCESS && vkCreatePipelineLayout(d, &pl, nullptr, &layout_) == VK_SUCCESS &&
              vkCreateDescriptorPool(d, &pi, nullptr, &pool_) == VK_SUCCESS && vkCreateSampler(d, &si, nullptr, &sampler_) == VK_SUCCESS;
    ai.descriptorPool     = pool_;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts        = &set_layout_;
    ok = ok && vkAllocateDescriptorSets(d, &ai, &set_) == VK_SUCCESS;

    VkShaderModule modules[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (int i = 0; i < 2; ++i) {
        VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        m.codeSize = spirv[i].size() * 4;
        m.pCode    = spirv[i].data();
        ok = ok && vkCreateShaderModule(d, &m, nullptr, &modules[i]) == VK_SUCCESS;
        stages[i].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage  = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = modules[i];
        stages[i].pName  = "main";
    }
    const VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = config_.host_samples;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable = ds.depthWriteEnable = config_.host_depth;
    ds.depthCompareOp  = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState cb{};
    cb.blendEnable         = VK_TRUE;
    cb.srcColorBlendFactor = cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cb.dstColorBlendFactor = cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cb.colorWriteMask      = 0xF;
    VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    bs.attachmentCount = 1;
    bs.pAttachments    = &cb;
    const VkDynamicState dynamic[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dy{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dy.dynamicStateCount = 2;
    dy.pDynamicStates    = dynamic;
    VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vi;
    info.pInputAssemblyState = &ia;
    info.pViewportState = &vp;
    info.pRasterizationState = &rs;
    info.pMultisampleState = &ms;
    info.pDepthStencilState = &ds;
    info.pColorBlendState = &bs;
    info.pDynamicState = &dy;
    info.layout = layout_;
    info.renderPass = pass;
    ok = ok && vkCreateGraphicsPipelines(d, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline_) == VK_SUCCESS;
    for (VkShaderModule m : modules) if (m) vkDestroyShaderModule(d, m, nullptr);
    if (!ok) say("画面に重ねる用意に失敗した", true);
    return ok;
}

void FigureLayer::point_overlay() {
    if (pointed_ == renderer_.target_revision() || !renderer_.color_view()) return;
    pointed_ = renderer_.target_revision();  // 描き先を作り直した時は、 GPU の手が空いている
    const VkDescriptorImageInfo images[] = {{sampler_, renderer_.color_view(), VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                                            {sampler_, renderer_.depth_view(), VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet w[2]{};
    for (std::uint32_t i = 0; i < 2; ++i) {
        w[i].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        w[i].dstSet          = set_;
        w[i].dstBinding      = i;
        w[i].descriptorCount = 1;
        w[i].descriptorType  = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        w[i].pImageInfo      = &images[i];
    }
    vkUpdateDescriptorSets(device_.device, 2, w, 0, nullptr);
}

void FigureLayer::update(const render::FrameContext& frame) {
    if (!ready_) return;
    if (loading_.valid()) {
        if (loading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) take(loading_.get());
    } else if (const double now = now_seconds(); now >= next_look_) {
        next_look_ = now + config_.watch_seconds;
        if (std::string path; watch_.poll(path)) loading_ = std::async(std::launch::async, [this, path] { return read(path); });
        for (const std::string& name : watch_.take_ignored()) say("読まなかった: " + name + " (先頭が EFIG ではない。 別のソフトのファイル)", true);
    }
    time_ += frame.dt * speed_;
}

void FigureLayer::prepare_hook(VkCommandBuffer cmd, std::uint32_t, const render::FrameContext& frame, void* user) {
    static_cast<FigureLayer*>(user)->prepare(cmd, frame);
}

void FigureLayer::prepare(VkCommandBuffer cmd, const render::FrameContext& frame) {
    const Figure* f = renderer_.figure();
    if (!ready_ || !f || !frame.extent.width || !frame.extent.height) return;
    std::string error;
    if (!renderer_.resize(frame.extent.width, frame.extent.height, error)) { say(error, true); return; }
    point_overlay();
    std::memcpy(view_.view.data(), frame.view, sizeof(frame.view));
    std::memcpy(view_.projection.data(), frame.proj, sizeof(frame.proj));
    view_.time = time_;
    sample_pose(*f, clip_.empty() ? -1 : f->find_clip(clip_), time_, pose_);
    renderer_.record(cmd, pose_, view_, options_, weights_);
}

void FigureLayer::record(VkCommandBuffer cmd, VkExtent2D extent) {
    if (!ready_ || !renderer_.figure() || !pointed_ || !renderer_.color_view()) return;
    const VkViewport vp{0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height), 0, 1};
    const VkRect2D   sc{{0, 0}, extent};
    const std::int32_t linear = linear_target_ ? 1 : 0;
    vkCmdSetViewport(cmd, 0, 1, &vp);
    vkCmdSetScissor(cmd, 0, 1, &sc);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set_, 0, nullptr);
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, 4, &linear);
    vkCmdDraw(cmd, 3, 1, 0, 0);
}

void FigureLayer::shutdown() {
    if (loading_.valid()) loading_.wait();
    loading_ = {};
    renderer_.shutdown();
    if (const VkDevice d = device_.device) {
        if (pipeline_) vkDestroyPipeline(d, pipeline_, nullptr);
        if (layout_) vkDestroyPipelineLayout(d, layout_, nullptr);
        if (pool_) vkDestroyDescriptorPool(d, pool_, nullptr);
        if (set_layout_) vkDestroyDescriptorSetLayout(d, set_layout_, nullptr);
        if (sampler_) vkDestroySampler(d, sampler_, nullptr);
    }
    pipeline_ = VK_NULL_HANDLE; layout_ = VK_NULL_HANDLE; pool_ = VK_NULL_HANDLE; set_layout_ = VK_NULL_HANDLE; sampler_ = VK_NULL_HANDLE; set_ = VK_NULL_HANDLE;
    device_  = {};
    pointed_ = 0;
    ready_   = false;
}

}  // namespace ergo::figure
