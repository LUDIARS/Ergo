#include "ergo/figure/figure_renderer.h"

#include "figure_gpu.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <set>

namespace ergo::figure {
namespace {

using detail::Gpu;
using detail::GpuBuffer;
using detail::GpuImage;

constexpr VkFormat              kColor   = VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat              kDepth   = VK_FORMAT_D32_SFLOAT;
constexpr VkSampleCountFlagBits kSamples = VK_SAMPLE_COUNT_4_BIT;
constexpr std::uint32_t         kFirstImage = 2;  // 0 = 値の塊、 1 = 骨
constexpr VkDeviceSize          kSpareBones = 2 * sizeof(Mat4);

// 影の絵を描く式。 奥行きだけを残す。 途中の濃さは、 画素を抜いて表す。
constexpr char kShadowVertex[] = R"(#version 450
layout(location=0) in vec3 position;
layout(location=1) in vec4 skinIndex;
layout(location=2) in vec4 skinWeight;
layout(set=0,binding=1,std430) readonly buffer Bones{mat4 bones[];};
layout(push_constant) uniform Push{mat4 toLight;vec4 bind[3];vec4 more;};
void main(){
  vec4 p=vec4(position,1.);p=vec4(dot(bind[0],p),dot(bind[1],p),dot(bind[2],p),1.);
  vec3 w=vec3(0.);
  for(int i=0;i<4;++i)w+=(bones[int(skinIndex[i])]*p).xyz*skinWeight[i];
  gl_Position=toLight*vec4(w,1.);
  gl_Position.z=(gl_Position.z+gl_Position.w)*.5;
}
)";
constexpr char kShadowFragment[] = R"(#version 450
layout(push_constant) uniform Push{mat4 toLight;vec4 bind[3];vec4 more;};
void main(){
  if(more.x<.999){
    ivec2 q=ivec2(gl_FragCoord.xy)&1;
    if((float((q.x^q.y)*2+q.y)+.5)*.25>more.x)discard;
  }
}
)";

struct ShadowPush {
    float to_light[16];
    float bind[12];
    float more[4];
};
static_assert(sizeof(ShadowPush) == 128, "push constant はどの GPU にも 128 バイトまで");

VkCullModeFlags cull_flags(FigureCull c) {
    return c == FigureCull::None ? VK_CULL_MODE_NONE : c == FigureCull::Front ? VK_CULL_MODE_FRONT_BIT : VK_CULL_MODE_BACK_BIT;
}

VkFormat vertex_format(const FigureAttribute& a) {
    const std::uint32_t i = a.components - 1;
    switch (a.format) {
        case FigureFormat::F32: return std::array{VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT}[i];
        case FigureFormat::U8Norm: return std::array{VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_UNDEFINED, VK_FORMAT_R8G8B8A8_UNORM}[i];
        case FigureFormat::S8Norm: return std::array{VK_FORMAT_R8_SNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_UNDEFINED, VK_FORMAT_R8G8B8A8_SNORM}[i];
        case FigureFormat::U16Norm: return std::array{VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_UNDEFINED, VK_FORMAT_R16G16B16A16_UNORM}[i];
        case FigureFormat::S16Norm: return std::array{VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_UNDEFINED, VK_FORMAT_R16G16B16A16_SNORM}[i];
    }
    return VK_FORMAT_UNDEFINED;
}

VkDeviceSize align_up(VkDeviceSize n, VkDeviceSize a) { return a ? (n + a - 1) / a * a : n; }

struct BoundInput {
    VkFormat      format = VK_FORMAT_R32G32B32A32_SFLOAT;
    std::uint32_t stride = 0;
    VkDeviceSize  offset = 0;  ///< 形のバッファの中
};

}  // namespace

struct FigureRenderer::Impl {
    Gpu           gpu;
    std::uint32_t frames = 3, frame = 0;
    VkDeviceSize  uniform_align = 256, storage_align = 256;

    VkRenderPass  shadow_pass = VK_NULL_HANDLE, color_pass = VK_NULL_HANDLE;
    VkSampler     shadow_sampler = VK_NULL_HANDLE;
    VkPipelineCache pipeline_cache = VK_NULL_HANDLE;
    struct Layout { VkDescriptorSetLayout set = VK_NULL_HANDLE; VkPipelineLayout pipeline = VK_NULL_HANDLE; };
    std::map<std::size_t, Layout>     layouts;    ///< 画像の数ごと
    Layout                            shadow_layout;
    std::map<std::string, VkPipeline> pipelines;  ///< 式と描き方ごと。 モデルを載せ替えても使い回す

    GpuImage      color, color_ms, depth_ms;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    std::uint32_t width = 0, height = 0, revision = 0;

    struct Item {
        VkPipeline              first = VK_NULL_HANDLE, second = VK_NULL_HANDLE, shadow = VK_NULL_HANDLE;
        VkPipelineLayout        layout = VK_NULL_HANDLE;
        VkDescriptorSet         set = VK_NULL_HANDLE, shadow_set = VK_NULL_HANDLE;
        std::vector<BoundInput> inputs, shadow_inputs;
        VkDeviceSize            uniform = 0;
        int                     bind_offset = -1;  ///< 値の塊の中の bind の場所
    };
    /// モデル 1 つ分の GPU の物。 載せ替えは丸ごと入れ替える。
    struct Model {
        GpuBuffer              shape, uniforms, bones;
        GpuBuffer              pictures;  ///< 差し替える画。 フレームごと
        VkDeviceSize           picture_frame = 0;
        std::vector<std::vector<FigureShapeMix>> shown;  ///< 形の組ごとの、 今 GPU にある混ぜ方
        std::vector<GpuImage>  images;
        std::vector<VkSampler> samplers;
        GpuImage               shadow_map, white;
        VkFramebuffer          shadow_framebuffer = VK_NULL_HANDLE;
        VkDescriptorPool       pool = VK_NULL_HANDLE;
        std::vector<Item>      items;
        std::vector<VkDeviceSize> skin_offsets;
        VkDeviceSize           uniform_frame = 0, bone_frame = 0;
        std::uint32_t          shadow_size = 0, triangles = 0;
        std::set<std::string>  used;
    } model;

    void free(Model& m) {
        const VkDevice d = gpu.device;
        if (m.pool) vkDestroyDescriptorPool(d, m.pool, nullptr);
        if (m.shadow_framebuffer) vkDestroyFramebuffer(d, m.shadow_framebuffer, nullptr);
        for (VkSampler s : m.samplers) vkDestroySampler(d, s, nullptr);
        for (GpuImage& i : m.images) gpu.free(i);
        gpu.free(m.shadow_map);
        gpu.free(m.white);
        gpu.free(m.shape);
        gpu.free(m.uniforms);
        gpu.free(m.bones);
        gpu.free(m.pictures);
        m = {};
    }
    void free_target() {
        if (framebuffer) vkDestroyFramebuffer(gpu.device, framebuffer, nullptr);
        framebuffer = VK_NULL_HANDLE;
        gpu.free(color);
        gpu.free(color_ms);
        gpu.free(depth_ms);
        width = height = 0;
    }

    bool make_passes();
    bool make_layout(std::size_t images, bool shadow, Layout& out);
    VkPipeline make_pipeline(const FigureDraw& draw, const std::vector<BoundInput>& inputs, VkPipelineLayout layout, FigureCull cull,
                             bool shadow, const std::vector<std::uint32_t>& vertex, const std::vector<std::uint32_t>& fragment);
    bool upload(const Figure& f, Model& m);
    void replace(VkCommandBuffer cmd, const Figure& f, const FigureShapes& shapes, const std::vector<FigureShapeMix>& mix, VkDeviceSize at, Model& m);
    std::vector<std::uint8_t> mixed;
};

/// 画像の一部を、 混ぜた画に差し替える。 `at` は m.pictures の中の、 このフレームの場所。
void FigureRenderer::Impl::replace(VkCommandBuffer cmd, const Figure& f, const FigureShapes& shapes, const std::vector<FigureShapeMix>& mix,
                                   VkDeviceSize at, Model& m) {
    if (shapes.rects.empty()) return;
    blend_shapes(f, shapes, mix, mixed);
    std::memcpy(static_cast<std::uint8_t*>(m.pictures.mapped) + at, mixed.data(), mixed.size());
    std::vector<VkBufferImageCopy> copies;
    for (const FigureRect& r : shapes.rects) {
        VkBufferImageCopy c{};
        c.bufferOffset     = at;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageOffset      = {static_cast<std::int32_t>(r.x), static_cast<std::int32_t>(r.y), 0};
        c.imageExtent      = {r.width, r.height, 1};
        copies.push_back(c);
        at += VkDeviceSize(r.width) * r.height * 4;
    }
    const VkImage image = m.images[shapes.image].image;
    const auto    read  = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT;
    Gpu::barrier(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                 read, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdCopyBufferToImage(cmd, m.pictures.buffer, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, static_cast<std::uint32_t>(copies.size()), copies.data());
    Gpu::barrier(cmd, image, VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                 VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, read, VK_ACCESS_SHADER_READ_BIT);
}

bool FigureRenderer::Impl::make_passes() {
    const auto dependency = [](std::uint32_t from, std::uint32_t to, VkPipelineStageFlags ss, VkAccessFlags sa, VkPipelineStageFlags ds, VkAccessFlags da) {
        VkSubpassDependency d{};
        d.srcSubpass = from; d.dstSubpass = to; d.srcStageMask = ss; d.srcAccessMask = sa; d.dstStageMask = ds; d.dstAccessMask = da;
        return d;
    };
    const VkPipelineStageFlags depth_stages = VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags        depth_write  = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    const auto attachment = [](VkFormat format, VkSampleCountFlagBits samples, VkAttachmentLoadOp load, VkAttachmentStoreOp store, VkImageLayout end) {
        VkAttachmentDescription a{};
        a.format = format; a.samples = samples; a.loadOp = load; a.storeOp = store;
        a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED; a.finalLayout = end;
        return a;
    };
    const auto create = [&](const std::vector<VkAttachmentDescription>& at, const VkSubpassDescription& sub, const std::vector<VkSubpassDependency>& deps, VkRenderPass& out) {
        VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        info.attachmentCount = static_cast<std::uint32_t>(at.size()); info.pAttachments = at.data();
        info.subpassCount = 1; info.pSubpasses = &sub;
        info.dependencyCount = static_cast<std::uint32_t>(deps.size()); info.pDependencies = deps.data();
        return vkCreateRenderPass(gpu.device, &info, nullptr, &out) == VK_SUCCESS;
    };

    const VkAttachmentReference shadow_ref{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription shadow{};
    shadow.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    shadow.pDepthStencilAttachment = &shadow_ref;
    if (!create({attachment(kDepth, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL)}, shadow,
                {dependency(VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | depth_stages, VK_ACCESS_SHADER_READ_BIT | depth_write, depth_stages, depth_write),
                 dependency(0, VK_SUBPASS_EXTERNAL, depth_stages, depth_write, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT)}, shadow_pass)) return false;

    const VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, resolve_ref{1, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkAttachmentReference depth_ref{2, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription main{};
    main.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    main.colorAttachmentCount = 1;
    main.pColorAttachments = &color_ref;
    main.pResolveAttachments = &resolve_ref;
    main.pDepthStencilAttachment = &depth_ref;
    const VkPipelineStageFlags all = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | depth_stages;
    const VkAccessFlags        write = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | depth_write;
    return create({attachment(kColor, kSamples, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_DONT_CARE, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL),
                   attachment(kColor, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL),
                   attachment(kDepth, kSamples, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL)}, main,
                  {dependency(VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | all, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | write, all, write),
                   dependency(0, VK_SUBPASS_EXTERNAL, all, write, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT)}, color_pass);
}

bool FigureRenderer::Impl::make_layout(std::size_t images, bool shadow, Layout& out) {
    std::vector<VkDescriptorSetLayoutBinding> b;
    if (!shadow) b.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr});
    b.push_back({1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_VERTEX_BIT, nullptr});
    for (std::size_t i = 0; i < images; ++i)
        b.push_back({static_cast<std::uint32_t>(kFirstImage + i), VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr});
    VkDescriptorSetLayoutCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    info.bindingCount = static_cast<std::uint32_t>(b.size());
    info.pBindings    = b.data();
    if (vkCreateDescriptorSetLayout(gpu.device, &info, nullptr, &out.set) != VK_SUCCESS) return false;
    const VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(ShadowPush)};
    VkPipelineLayoutCreateInfo p{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    p.setLayoutCount = 1;
    p.pSetLayouts    = &out.set;
    if (shadow) { p.pushConstantRangeCount = 1; p.pPushConstantRanges = &push; }
    return vkCreatePipelineLayout(gpu.device, &p, nullptr, &out.pipeline) == VK_SUCCESS;
}

VkPipeline FigureRenderer::Impl::make_pipeline(const FigureDraw& draw, const std::vector<BoundInput>& inputs, VkPipelineLayout layout, FigureCull cull,
                                               bool shadow, const std::vector<std::uint32_t>& vertex, const std::vector<std::uint32_t>& fragment) {
    VkPipelineShaderStageCreateInfo stages[2]{};
    VkShaderModule modules[2] = {VK_NULL_HANDLE, VK_NULL_HANDLE};
    const std::vector<std::uint32_t>* code[2] = {&vertex, &fragment};
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        m.codeSize = code[i]->size() * 4;
        m.pCode    = code[i]->data();
        ok = ok && vkCreateShaderModule(gpu.device, &m, nullptr, &modules[i]) == VK_SUCCESS;
        stages[i].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].stage  = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        stages[i].module = modules[i];
        stages[i].pName  = "main";
    }
    std::vector<VkVertexInputBindingDescription>   bindings;
    std::vector<VkVertexInputAttributeDescription> attributes;
    for (std::uint32_t i = 0; i < inputs.size(); ++i) {
        bindings.push_back({i, inputs[i].stride, VK_VERTEX_INPUT_RATE_VERTEX});
        attributes.push_back({i, i, inputs[i].format, 0});
    }
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vi.vertexBindingDescriptionCount   = static_cast<std::uint32_t>(bindings.size());
    vi.pVertexBindingDescriptions      = bindings.data();
    vi.vertexAttributeDescriptionCount = static_cast<std::uint32_t>(attributes.size());
    vi.pVertexAttributeDescriptions    = attributes.data();
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    rs.cullMode  = cull_flags(cull);
    // 影の絵は上下を返さずに描くので、 面の回りの向きが逆に見える
    rs.frontFace = shadow ? VK_FRONT_FACE_CLOCKWISE : VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = shadow ? VK_SAMPLE_COUNT_1_BIT : kSamples;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable  = shadow || draw.depth_test;
    // 足元の影は奥行きも残す。 残さないと、 ゲームの床と重ねたときに床の後ろと見なされて消える
    ds.depthWriteEnable = shadow || draw.depth_write || draw.ground;
    ds.depthCompareOp   = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState cb{};
    cb.colorWriteMask = 0xF;
    cb.blendEnable    = draw.blend;
    cb.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    cb.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    cb.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    cb.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    VkPipelineColorBlendStateCreateInfo bs{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    bs.attachmentCount = shadow ? 0 : 1;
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
    info.layout = layout;
    info.renderPass = shadow ? shadow_pass : color_pass;
    VkPipeline out = VK_NULL_HANDLE;
    if (ok && vkCreateGraphicsPipelines(gpu.device, pipeline_cache, 1, &info, nullptr, &out) != VK_SUCCESS) out = VK_NULL_HANDLE;
    for (VkShaderModule m : modules) if (m) vkDestroyShaderModule(gpu.device, m, nullptr);
    return out;
}

/// 形と画像を GPU に送る。 形は bin を丸ごと 1 つのバッファに置く (場所の数字がそのまま使える)。
bool FigureRenderer::Impl::upload(const Figure& f, Model& m) {
    const VkDeviceSize shape_size = align_up(f.bin.size(), 16) + 16;  // 後ろの 16 バイトは、 持っていない頂点の値の代わり
    std::uint64_t pixels = 4;
    for (const FigureImage& i : f.images) pixels += std::uint64_t(i.width) * i.height * 4;
    GpuBuffer stage, picture;
    const VkBufferUsageFlags src = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    bool ok = gpu.buffer(shape_size, src, true, stage) && gpu.buffer(pixels, src, true, picture) &&
              gpu.buffer(shape_size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, false, m.shape);
    VkCommandBuffer cmd = ok ? gpu.begin() : VK_NULL_HANDLE;
    ok = ok && cmd;
    if (ok) {
        auto* s = static_cast<std::uint8_t*>(stage.mapped);
        if (!f.bin.empty()) std::memcpy(s, f.bin.data(), f.bin.size());
        const float missing[4] = {0, 0, 0, 1};
        std::memcpy(s + shape_size - 16, missing, 16);
        const VkBufferCopy copy{0, 0, shape_size};
        vkCmdCopyBuffer(cmd, stage.buffer, m.shape.buffer, 1, &copy);
        VkMemoryBarrier mb{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        mb.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_VERTEX_INPUT_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
    }

    auto* px = static_cast<std::uint8_t*>(picture.mapped);
    VkDeviceSize at = 0;
    const VkImageAspectFlags color_aspect = VK_IMAGE_ASPECT_COLOR_BIT;
    const auto send = [&](std::uint32_t w, std::uint32_t h, const std::uint8_t* rgba, const FigureImage& spec, GpuImage& out) {
        std::uint32_t levels = 1;
        if (spec.mipmaps) for (std::uint32_t k = std::max(w, h); k > 1; k /= 2) ++levels;
        if (!gpu.image(w, h, levels, VK_SAMPLE_COUNT_1_BIT, spec.srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM,
                       VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, color_aspect, out)) return false;
        std::memcpy(px + at, rgba, std::size_t(w) * h * 4);
        const auto stage_t = VK_PIPELINE_STAGE_TRANSFER_BIT;
        Gpu::barrier(cmd, out.image, color_aspect, 0, levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                     VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, 0, stage_t, VK_ACCESS_TRANSFER_WRITE_BIT);
        VkBufferImageCopy copy{};
        copy.bufferOffset     = at;
        copy.imageSubresource = {color_aspect, 0, 0, 1};
        copy.imageExtent      = {w, h, 1};
        vkCmdCopyBufferToImage(cmd, picture.buffer, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
        at += VkDeviceSize(w) * h * 4;
        for (std::uint32_t k = 0; k < levels; ++k) {
            if (k + 1 < levels) {
                Gpu::barrier(cmd, out.image, color_aspect, k, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                             stage_t, VK_ACCESS_TRANSFER_WRITE_BIT, stage_t, VK_ACCESS_TRANSFER_READ_BIT);
                const auto half = [](std::uint32_t n, std::uint32_t l) { return static_cast<std::int32_t>(std::max(1u, n >> l)); };
                VkImageBlit blit{};
                blit.srcSubresource = {color_aspect, k, 0, 1};
                blit.dstSubresource = {color_aspect, k + 1, 0, 1};
                blit.srcOffsets[1]  = {half(w, k), half(h, k), 1};
                blit.dstOffsets[1]  = {half(w, k + 1), half(h, k + 1), 1};
                vkCmdBlitImage(cmd, out.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, out.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
            }
            const bool last = k + 1 == levels;
            Gpu::barrier(cmd, out.image, color_aspect, k, 1, last ? VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, stage_t, last ? VK_ACCESS_TRANSFER_WRITE_BIT : VK_ACCESS_TRANSFER_READ_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_VERTEX_SHADER_BIT, VK_ACCESS_SHADER_READ_BIT);
        }
        return true;
    };
    const auto sampler = [&](const FigureImage& spec) {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = spec.nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
        info.mipmapMode   = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = info.addressModeV = info.addressModeW = spec.repeat ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        info.maxLod       = spec.mipmaps ? VK_LOD_CLAMP_NONE : 0.0f;
        VkSampler out = VK_NULL_HANDLE;
        ok = ok && vkCreateSampler(gpu.device, &info, nullptr, &out) == VK_SUCCESS;
        if (out) m.samplers.push_back(out);
    };
    for (const FigureImage& i : f.images) {
        m.images.emplace_back();
        ok = ok && send(i.width, i.height, f.bin.data() + i.offset, i, m.images.back());
        sampler(i);
    }
    const std::uint8_t white[4] = {255, 255, 255, 255};
    ok = ok && send(1, 1, white, FigureImage{}, m.white);
    sampler(FigureImage{});
    if (cmd) ok = gpu.finish(cmd) && ok;
    gpu.free(stage);
    gpu.free(picture);
    return ok;
}

FigureRenderer::FigureRenderer() : impl_(std::make_unique<Impl>()) {}
FigureRenderer::~FigureRenderer() { shutdown(); }

bool FigureRenderer::initialize(const FigureDevice& d, std::string& error) {
    Impl& s = *impl_;
    if (!d.physical || !d.device || !d.queue) { error = "Vulkan の用意ができていない"; return false; }
    s.gpu = {d.physical, d.device, d.queue, VK_NULL_HANDLE};
    s.frames = std::max(1u, d.frames);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(d.physical, &props);
    s.uniform_align = props.limits.minUniformBufferOffsetAlignment;
    s.storage_align = props.limits.minStorageBufferOffsetAlignment;
    VkFormatProperties depth;
    vkGetPhysicalDeviceFormatProperties(d.physical, kDepth, &depth);
    const VkFormatFeatureFlags need = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    if ((depth.optimalTilingFeatures & need) != need) { error = "この GPU は D32 の奥行きを読めない"; return false; }

    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.flags            = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
    pool.queueFamilyIndex = d.family;
    VkSamplerCreateInfo shadow{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    const bool linear = depth.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
    shadow.magFilter = shadow.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
    shadow.addressModeU = shadow.addressModeV = shadow.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    shadow.compareEnable = VK_TRUE;
    shadow.compareOp     = VK_COMPARE_OP_LESS_OR_EQUAL;
    const VkPipelineCacheCreateInfo cache{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    if (vkCreateCommandPool(d.device, &pool, nullptr, &s.gpu.pool) != VK_SUCCESS || vkCreateSampler(d.device, &shadow, nullptr, &s.shadow_sampler) != VK_SUCCESS ||
        vkCreatePipelineCache(d.device, &cache, nullptr, &s.pipeline_cache) != VK_SUCCESS || !s.make_passes() || !s.make_layout(0, true, s.shadow_layout)) {
        error = "描く用意に失敗した";
        shutdown();
        return false;
    }
    return true;
}

void FigureRenderer::shutdown() {
    Impl& s = *impl_;
    const VkDevice d = s.gpu.device;
    if (!d) return;
    vkDeviceWaitIdle(d);
    s.free(s.model);
    s.free_target();
    for (auto& [k, p] : s.pipelines) vkDestroyPipeline(d, p, nullptr);
    const auto drop = [&](Impl::Layout& l) {
        if (l.pipeline) vkDestroyPipelineLayout(d, l.pipeline, nullptr);
        if (l.set) vkDestroyDescriptorSetLayout(d, l.set, nullptr);
    };
    for (auto& [n, l] : s.layouts) drop(l);
    drop(s.shadow_layout);
    if (s.pipeline_cache) vkDestroyPipelineCache(d, s.pipeline_cache, nullptr);
    if (s.shadow_sampler) vkDestroySampler(d, s.shadow_sampler, nullptr);
    if (s.shadow_pass) vkDestroyRenderPass(d, s.shadow_pass, nullptr);
    if (s.color_pass) vkDestroyRenderPass(d, s.color_pass, nullptr);
    if (s.gpu.pool) vkDestroyCommandPool(d, s.gpu.pool, nullptr);
    impl_ = std::make_unique<Impl>();
    figure_.reset();
}

std::vector<ShaderRequest> FigureRenderer::shader_requests(const Figure& figure) {
    std::vector<ShaderRequest> r = {{ShaderStage::Vertex, kShadowVertex}, {ShaderStage::Fragment, kShadowFragment}};
    for (const FigureProgram& p : figure.programs) {
        r.push_back({ShaderStage::Vertex, p.vertex});
        r.push_back({ShaderStage::Fragment, p.fragment});
    }
    return r;
}

bool FigureRenderer::set_figure(std::shared_ptr<const Figure> figure, const std::vector<std::vector<std::uint32_t>>& spirv, std::string& error) {
    Impl& s = *impl_;
    if (!s.gpu.device) { error = "描く用意ができていない"; return false; }
    if (!figure || spirv.size() != 2 + figure->programs.size() * 2) { error = "式の数が合わない"; return false; }
    const Figure& f = *figure;
    Impl::Model   m;
    const auto fail = [&](const char* why) {
        s.free(m);
        error = why;
        return false;
    };
    if (!s.upload(f, m)) return fail("形か画像を GPU に載せられない");
    const VkDeviceSize spare = align_up(f.bin.size(), 16);

    // 影の絵
    m.shadow_size = f.light.map_size;
    if (!s.gpu.image(m.shadow_size, m.shadow_size, 1, VK_SAMPLE_COUNT_1_BIT, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
                     VK_IMAGE_ASPECT_DEPTH_BIT, m.shadow_map)) return fail("影の絵を作れない");
    VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    fb.renderPass = s.shadow_pass;
    fb.attachmentCount = 1;
    fb.pAttachments = &m.shadow_map.view;
    fb.width = fb.height = m.shadow_size;
    fb.layers = 1;
    if (vkCreateFramebuffer(s.gpu.device, &fb, nullptr, &m.shadow_framebuffer) != VK_SUCCESS) return fail("影の絵を作れない");

    // 毎フレーム書く物
    for (const FigureSkin& k : f.skins) {
        m.skin_offsets.push_back(m.bone_frame);
        m.bone_frame += align_up(std::max<VkDeviceSize>(k.bones.size() * sizeof(Mat4), kSpareBones), s.storage_align);
    }
    m.skin_offsets.push_back(m.bone_frame);  // 骨の無い物が使う、 動かない行列
    m.bone_frame += align_up(kSpareBones, s.storage_align);
    m.items.resize(f.draws.size());
    std::uint32_t images = 0;
    for (std::size_t i = 0; i < f.draws.size(); ++i) {
        m.items[i].uniform = m.uniform_frame;
        m.uniform_frame += align_up(f.programs[f.draws[i].program].block_size, s.uniform_align);
        images += static_cast<std::uint32_t>(f.draws[i].images.size());
    }
    if (!s.gpu.buffer(m.uniform_frame * s.frames, VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, true, m.uniforms) ||
        !s.gpu.buffer(m.bone_frame * s.frames, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, true, m.bones)) return fail("値の置き場所を作れない");

    for (const FigureShapes& k : f.shapes) m.picture_frame += k.bytes();
    m.shown.resize(f.shapes.size());
    if (m.picture_frame && !s.gpu.buffer(m.picture_frame * s.frames, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, m.pictures)) return fail("差し替える画の置き場所を作れない");

    const std::uint32_t count = static_cast<std::uint32_t>(f.draws.size());
    const VkDescriptorPoolSize sizes[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, count}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, count * 2},
                                          {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, std::max(1u, images)}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = count * 2;
    pool.poolSizeCount = 3;
    pool.pPoolSizes = sizes;
    if (vkCreateDescriptorPool(s.gpu.device, &pool, nullptr, &m.pool) != VK_SUCCESS) return fail("値のつなぎ先を作れない");

    std::vector<std::string> keys;
    for (const ShaderRequest& r : shader_requests(f)) keys.push_back(FigureShaders::key(r));
    for (std::size_t i = 0; i < f.draws.size(); ++i) {
        const FigureDraw&     d = f.draws[i];
        const FigureProgram&  p = f.programs[d.program];
        const FigureGeometry& g = f.geometries[d.geometry];
        Impl::Item&           item = m.items[i];
        const auto bind_input = [&](const std::string& name) {
            BoundInput b;
            b.offset = spare;
            if (const FigureAttribute* a = g.find(name)) b = {vertex_format(*a), a->stride(), a->offset};
            return b;
        };
        for (const FigureInput& in : p.inputs) item.inputs.push_back(bind_input(in.name));
        for (const FigureSlot& q : p.slots) if (q.value == FigureValue::Bind) item.bind_offset = static_cast<int>(q.offset);

        auto it = s.layouts.find(d.images.size());
        if (it == s.layouts.end()) {
            it = s.layouts.emplace(d.images.size(), Impl::Layout{}).first;
            if (!s.make_layout(d.images.size(), false, it->second)) return fail("値のつなぎ方を作れない");
        }
        item.layout = it->second.pipeline;

        const auto pipeline = [&](const std::vector<BoundInput>& in, std::size_t vertex, VkPipelineLayout layout, FigureCull cull, bool shadow) {
            std::string key = keys[vertex] + keys[vertex + 1] + "|" + std::to_string(int(cull)) + (shadow ? "s" : "c");
            if (!shadow) key += std::string(d.blend ? "b" : "-") + (d.depth_test ? "t" : "-") + (d.depth_write || d.ground ? "w" : "-");
            for (const BoundInput& b : in) key += "," + std::to_string(int(b.format)) + ":" + std::to_string(b.stride);
            m.used.insert(key);
            if (const auto found = s.pipelines.find(key); found != s.pipelines.end()) return found->second;
            const VkPipeline made = s.make_pipeline(d, in, layout, cull, shadow, spirv[vertex], spirv[vertex + 1]);
            if (made) s.pipelines[key] = made;
            return made;
        };
        const std::size_t vertex = 2 + d.program * 2u;
        if (d.two_sided_twice) {
            item.first  = pipeline(item.inputs, vertex, item.layout, FigureCull::Front, false);
            item.second = pipeline(item.inputs, vertex, item.layout, FigureCull::Back, false);
            if (!item.second) return fail("描き方を作れない");
        } else {
            item.first = pipeline(item.inputs, vertex, item.layout, d.cull, false);
        }
        if (!item.first) return fail("描き方を作れない");

        VkDescriptorSetLayout set_layouts[2] = {it->second.set, s.shadow_layout.set};
        VkDescriptorSet       sets[2]{};
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool     = m.pool;
        alloc.descriptorSetCount = d.casts_shadow ? 2 : 1;
        alloc.pSetLayouts        = set_layouts;
        if (vkAllocateDescriptorSets(s.gpu.device, &alloc, sets) != VK_SUCCESS) return fail("値のつなぎ先を作れない");
        item.set = sets[0];
        item.shadow_set = sets[1];
        const VkDescriptorBufferInfo values{m.uniforms.buffer, 0, p.block_size};
        const VkDescriptorBufferInfo bones{m.bones.buffer, 0, d.skin >= 0 ? std::max<VkDeviceSize>(f.skins[d.skin].bones.size() * sizeof(Mat4), kSpareBones) : kSpareBones};
        std::vector<VkDescriptorImageInfo> pictures;
        for (const int k : d.images)
            pictures.push_back(k == -2 ? VkDescriptorImageInfo{s.shadow_sampler, m.shadow_map.view, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL}
                                       : VkDescriptorImageInfo{m.samplers[k < 0 ? f.images.size() : std::size_t(k)], k < 0 ? m.white.view : m.images[k].view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL});
        std::vector<VkWriteDescriptorSet> writes;
        const auto write = [&](VkDescriptorSet set, std::uint32_t binding, VkDescriptorType type, const VkDescriptorBufferInfo* b, const VkDescriptorImageInfo* im) {
            VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            w.dstSet = set; w.dstBinding = binding; w.descriptorCount = 1; w.descriptorType = type; w.pBufferInfo = b; w.pImageInfo = im;
            writes.push_back(w);
        };
        write(item.set, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, &values, nullptr);
        write(item.set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, &bones, nullptr);
        for (std::size_t k = 0; k < pictures.size(); ++k) write(item.set, static_cast<std::uint32_t>(kFirstImage + k), VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, nullptr, &pictures[k]);
        if (d.casts_shadow) write(item.shadow_set, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC, &bones, nullptr);
        vkUpdateDescriptorSets(s.gpu.device, static_cast<std::uint32_t>(writes.size()), writes.data(), 0, nullptr);

        if (d.casts_shadow) {
            item.shadow_inputs = {bind_input("position"), bind_input("skinIndex"), bind_input("skinWeight")};
            item.shadow = pipeline(item.shadow_inputs, 0, s.shadow_layout.pipeline, d.shadow_cull, true);
            if (!item.shadow) return fail("影の描き方を作れない");
        }
        m.triangles += d.index_count / 3;
    }

    // ここから先は失敗しない。 前の物を片付けて入れ替える
    vkDeviceWaitIdle(s.gpu.device);
    std::swap(s.model, m);
    s.free(m);
    for (auto it = s.pipelines.begin(); it != s.pipelines.end();) {
        if (s.model.used.count(it->first)) { ++it; continue; }
        vkDestroyPipeline(s.gpu.device, it->second, nullptr);
        it = s.pipelines.erase(it);
    }
    figure_ = std::move(figure);
    error.clear();
    return true;
}

bool FigureRenderer::resize(std::uint32_t w, std::uint32_t h, std::string& error) {
    Impl& s = *impl_;
    if (!s.gpu.device || !w || !h) { error = "描き先の大きさが違う"; return false; }
    if (w == s.width && h == s.height) return true;
    vkDeviceWaitIdle(s.gpu.device);
    s.free_target();
    const VkImageUsageFlags attach = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    bool ok = s.gpu.image(w, h, 1, kSamples, kColor, attach, VK_IMAGE_ASPECT_COLOR_BIT, s.color_ms) &&
              s.gpu.image(w, h, 1, VK_SAMPLE_COUNT_1_BIT, kColor, attach | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT, s.color) &&
              s.gpu.image(w, h, 1, kSamples, kDepth, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, s.depth_ms);
    if (ok) {
        const VkImageView views[] = {s.color_ms.view, s.color.view, s.depth_ms.view};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = s.color_pass;
        fb.attachmentCount = 3;
        fb.pAttachments = views;
        fb.width = w;
        fb.height = h;
        fb.layers = 1;
        ok = vkCreateFramebuffer(s.gpu.device, &fb, nullptr, &s.framebuffer) == VK_SUCCESS;
    }
    ++s.revision;
    if (!ok) {
        s.free_target();
        error = "描き先を作れない";
        return false;
    }
    s.width = w;
    s.height = h;
    return true;
}

void FigureRenderer::record(VkCommandBuffer cmd, const FigurePose& pose, const FigureView& view, const FigureDrawOptions& options,
                            const FigureWeights& weights) {
    Impl& s = *impl_;
    if (!figure_ || !s.framebuffer || pose.bones.size() != figure_->bones.size()) return;
    const Figure& f = *figure_;
    Impl::Model&  m = s.model;
    const std::uint32_t slot = s.frame++ % s.frames;
    const VkDeviceSize  uniform_base = slot * m.uniform_frame, bone_base = slot * m.bone_frame;

    FigureView sized = view;
    sized.width  = s.width;
    sized.height = s.height;
    const FigureFrame frame = begin_frame(f, sized);
    std::vector<std::uint8_t*> blocks(f.draws.size());
    for (std::size_t i = 0; i < f.draws.size(); ++i) {
        blocks[i] = static_cast<std::uint8_t*>(m.uniforms.mapped) + uniform_base + m.items[i].uniform;
        fill_values(f, f.draws[i], frame, blocks[i]);
    }
    apply_tables(f, pose, frame, blocks);
    apply_controls(f, weights, blocks);
    VkDeviceSize picture = slot * m.picture_frame;
    for (std::size_t i = 0; i < f.shapes.size(); ++i) {
        const FigureShapes& k = f.shapes[i];
        std::vector<FigureShapeMix> mix = shape_mix(k, weights);
        if (mix != m.shown[i]) {
            s.replace(cmd, f, k, mix, picture, m);
            m.shown[i] = std::move(mix);
        }
        picture += k.bytes();
    }
    auto* bones = static_cast<std::uint8_t*>(m.bones.mapped) + bone_base;
    std::vector<Mat4> matrices;
    for (std::size_t i = 0; i < f.skins.size(); ++i) {
        skin_matrices(f, f.skins[i], pose, frame.placement, matrices);
        if (matrices.size() < 2) matrices.resize(2, mat4_identity());
        std::memcpy(bones + m.skin_offsets[i], matrices.data(), matrices.size() * sizeof(Mat4));
    }
    const Mat4 still[2] = {mat4_identity(), mat4_identity()};
    std::memcpy(bones + m.skin_offsets.back(), still, sizeof(still));

    const auto bone_offset = [&](const FigureDraw& d) {
        return static_cast<std::uint32_t>(bone_base + (d.skin >= 0 ? m.skin_offsets[d.skin] : m.skin_offsets.back()));
    };
    const auto shape = [&](const FigureDraw& d, const std::vector<BoundInput>& inputs) {
        const FigureGeometry& g = f.geometries[d.geometry];
        VkBuffer     buffers[16];
        VkDeviceSize offsets[16];
        const std::uint32_t n = static_cast<std::uint32_t>(std::min<std::size_t>(inputs.size(), 16));
        for (std::uint32_t k = 0; k < n; ++k) { buffers[k] = m.shape.buffer; offsets[k] = inputs[k].offset; }
        if (n) vkCmdBindVertexBuffers(cmd, 0, n, buffers, offsets);
        vkCmdBindIndexBuffer(cmd, m.shape.buffer, g.index_offset, g.index_size == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32);
    };
    const auto start = [&](VkRenderPass pass, VkFramebuffer target, std::uint32_t w, std::uint32_t h, const VkClearValue* clears, std::uint32_t n) {
        VkRenderPassBeginInfo b{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        b.renderPass      = pass;
        b.framebuffer     = target;
        b.renderArea      = {{0, 0}, {w, h}};
        b.clearValueCount = n;
        b.pClearValues    = clears;
        vkCmdBeginRenderPass(cmd, &b, VK_SUBPASS_CONTENTS_INLINE);
        const VkViewport vp{0, 0, static_cast<float>(w), static_cast<float>(h), 0, 1};
        const VkRect2D   sc{{0, 0}, {w, h}};
        vkCmdSetViewport(cmd, 0, 1, &vp);
        vkCmdSetScissor(cmd, 0, 1, &sc);
    };

    VkClearValue clears[3]{};
    clears[0].depthStencil = {1.0f, 0};
    start(s.shadow_pass, m.shadow_framebuffer, m.shadow_size, m.shadow_size, clears, 1);
    for (std::size_t i = 0; i < f.draws.size(); ++i) {
        const FigureDraw& d = f.draws[i];
        const Impl::Item& item = m.items[i];
        if (!d.casts_shadow || !d.index_count) continue;
        ShadowPush push{};
        std::memcpy(push.to_light, frame.shadow_projection.data(), 64);
        Mat4 bind = mat4_identity();
        if (d.skin < 0) bind = mul(frame.placement, d.model);
        else if (item.bind_offset >= 0) std::memcpy(bind.data(), blocks[i] + item.bind_offset, 64);
        for (int r = 0; r < 3; ++r) for (int c = 0; c < 4; ++c) push.bind[r * 4 + c] = bind[c * 4 + r];
        push.more[0] = d.shadow_density;
        const std::uint32_t offset = bone_offset(d);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, item.shadow);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s.shadow_layout.pipeline, 0, 1, &item.shadow_set, 1, &offset);
        vkCmdPushConstants(cmd, s.shadow_layout.pipeline, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(push), &push);
        shape(d, item.shadow_inputs);
        vkCmdDrawIndexed(cmd, d.index_count, 1, d.first_index, 0, 0);
    }
    vkCmdEndRenderPass(cmd);

    clears[0] = {};
    std::memcpy(clears[0].color.float32, options.clear, sizeof(options.clear));
    clears[2].depthStencil = {1.0f, 0};
    start(s.color_pass, s.framebuffer, s.width, s.height, clears, 3);
    for (std::size_t i = 0; i < f.draws.size(); ++i) {
        const FigureDraw& d = f.draws[i];
        const Impl::Item& item = m.items[i];
        if ((d.ground && !options.ground) || !d.index_count) continue;
        const std::uint32_t offsets[2] = {static_cast<std::uint32_t>(uniform_base + item.uniform), bone_offset(d)};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, item.layout, 0, 1, &item.set, 2, offsets);
        shape(d, item.inputs);
        for (const VkPipeline p : {item.first, item.second}) {
            if (!p) continue;
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
            vkCmdDrawIndexed(cmd, d.index_count, 1, d.first_index, 0, 0);
        }
    }
    vkCmdEndRenderPass(cmd);
}

VkImageView   FigureRenderer::color_view() const { return impl_->color.view; }
VkImage       FigureRenderer::color_image() const { return impl_->color.image; }
VkImageView   FigureRenderer::depth_view() const { return impl_->depth_ms.view; }
std::uint32_t FigureRenderer::width() const { return impl_->width; }
std::uint32_t FigureRenderer::height() const { return impl_->height; }
std::uint32_t FigureRenderer::target_revision() const { return impl_->revision; }

FigureRenderer::Stats FigureRenderer::stats() const {
    return {static_cast<std::uint32_t>(impl_->model.items.size()), static_cast<std::uint32_t>(impl_->pipelines.size()), impl_->model.triangles};
}

}  // namespace ergo::figure
