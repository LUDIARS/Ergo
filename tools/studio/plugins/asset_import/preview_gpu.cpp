#include "preview_gpu.h"

#include "asset_catalog.h"
#include "formula_wireframe.h"
#include "png_writer.h"
#include "preview_shading.h"

#include <lorica/checked_size.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>
#include <stdexcept>
#include <vector>

namespace ergo::studio::plugins::asset_import {
namespace {

void check(VkResult result, const char* error) {
    if (result != VK_SUCCESS) throw std::runtime_error(error);
}

uint32_t memory_type(pictor::VulkanContext& vk, uint32_t mask, VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties properties{};
    vkGetPhysicalDeviceMemoryProperties(vk.physical_device(), &properties);
    for (uint32_t i = 0; i < properties.memoryTypeCount; ++i) {
        if ((mask & (1u << i)) && (properties.memoryTypes[i].propertyFlags & flags) == flags) return i;
    }
    throw std::runtime_error("no suitable memory for Visus preview");
}

struct Buffer {
    VkDevice device;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* mapped = nullptr;
    explicit Buffer(VkDevice owner) : device(owner) {}
    ~Buffer() { reset(); }
    void reset() {
        if (mapped) vkUnmapMemory(device, memory);
        if (buffer) vkDestroyBuffer(device, buffer, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        mapped = nullptr;
    }
    void create(pictor::VulkanContext& vk, VkDeviceSize bytes, VkBufferUsageFlags usage) {
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size = bytes;
        info.usage = usage;
        check(vkCreateBuffer(device, &info, nullptr, &buffer), "could not create Visus preview buffer");
        VkMemoryRequirements requirements{};
        vkGetBufferMemoryRequirements(device, buffer, &requirements);
        VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        allocation.allocationSize = requirements.size;
        allocation.memoryTypeIndex = memory_type(vk, requirements.memoryTypeBits,
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkAllocateMemory(device, &allocation, nullptr, &memory), "could not allocate Visus preview buffer");
        check(vkBindBufferMemory(device, buffer, memory, 0), "could not bind Visus preview buffer");
        check(vkMapMemory(device, memory, 0, bytes, 0, &mapped), "could not map Visus preview buffer");
    }
};

// One embedded texture (or the 1x1 dummy) plus its descriptor set. The set
// also binds the shared frame UBO, so a material draw is: bind set, push
// material constants, draw range.
struct GpuTexture {
    VkDevice device;
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    explicit GpuTexture(VkDevice owner) : device(owner) {}
    ~GpuTexture() { reset(); }
    GpuTexture(const GpuTexture&) = delete;
    GpuTexture& operator=(const GpuTexture&) = delete;
    GpuTexture(GpuTexture&& other) noexcept
        : device(other.device), image(other.image), memory(other.memory),
          view(other.view), set(other.set) {
        other.image = VK_NULL_HANDLE; other.memory = VK_NULL_HANDLE;
        other.view = VK_NULL_HANDLE; other.set = VK_NULL_HANDLE;
    }
    void reset() {
        if (view) vkDestroyImageView(device, view, nullptr);
        if (image) vkDestroyImage(device, image, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
        view = VK_NULL_HANDLE; image = VK_NULL_HANDLE; memory = VK_NULL_HANDLE;
        set = VK_NULL_HANDLE; // owned by the pool, freed with it
    }
};

// Push-constant material block; keep in sync with asset_preview.vert/frag.
struct MaterialPush {
    float base[4];
    float shade[4];
    float line[4];   // rgb + line width scale
    float params[4]; // bias, rim, outline pass, has texture
    float flags[4];  // flat, crystal, skin, transparent (double-sided
    // is pipeline culling, not a shader input)
    float face_flags[4]; // x: face, y: glasses, z: hair, w: has line colour
};
static_assert(sizeof(MaterialPush) == 96, "push constants must stay under 128 bytes");

MaterialPush material_push(const PreviewMaterial& m, bool outline_pass) {
    MaterialPush push{};
    std::copy(std::begin(m.base), std::end(m.base), push.base);
    push.base[3] = m.alpha;
    std::copy(std::begin(m.shade), std::end(m.shade), push.shade);
    // The wireframe modes read line.rgb as the line colour; materials
    // without one get the dark fallback (preview_shading.h). The outline
    // pass only draws has_line materials, so it is unaffected.
    const auto line = preview_wire_line_color(m);
    std::copy(line.begin(), line.end(), push.line);
    push.line[3] = m.line_width;
    push.params[0] = m.bias;
    push.params[1] = m.rim;
    push.params[2] = outline_pass ? 1.0f : 0.0f;
    push.params[3] = m.texture >= 0 ? 1.0f : 0.0f;
    push.flags[0] = m.flat ? 1.0f : 0.0f;
    push.flags[1] = m.crystal ? 1.0f : 0.0f;
    push.flags[2] = m.skin ? 1.0f : 0.0f;
    push.flags[3] = m.transparent ? 1.0f : 0.0f;
    push.face_flags[0] = m.face ? 1.0f : 0.0f;
    push.face_flags[1] = m.glasses ? 1.0f : 0.0f;
    push.face_flags[2] = m.hair ? 1.0f : 0.0f;
    push.face_flags[3] = m.has_line ? 1.0f : 0.0f;
    return push;
}

struct ScenePass {
    VkDevice device;
    VkImage depth = VK_NULL_HANDLE;
    VkDeviceMemory depth_memory = VK_NULL_HANDLE;
    VkImageView depth_view = VK_NULL_HANDLE;
    VkRenderPass pass = VK_NULL_HANDLE;
    VkFramebuffer framebuffer = VK_NULL_HANDLE;
    VkShaderModule vert = VK_NULL_HANDLE;
    VkShaderModule frag = VK_NULL_HANDLE;
    VkShaderModule line_vert = VK_NULL_HANDLE;
    VkShaderModule line_frag = VK_NULL_HANDLE;
    // Tessellated face pass (asset_preview_face.*), created lazily on the
    // first FaceFeatureMode::Tessellated frame; see ensure_tessellation().
    VkShaderModule face_vert = VK_NULL_HANDLE;
    VkShaderModule face_tesc = VK_NULL_HANDLE;
    VkShaderModule face_tese = VK_NULL_HANDLE;
    VkDescriptorSetLayout set_layout = VK_NULL_HANDLE;
    VkPipelineLayout layout = VK_NULL_HANDLE;
    // Opaque (back culled), double-sided (no cull), outline (front culled),
    // transparent (no cull, blended, no depth write).
    VkPipeline pipeline_opaque = VK_NULL_HANDLE;
    VkPipeline pipeline_double = VK_NULL_HANDLE;
    VkPipeline pipeline_outline = VK_NULL_HANDLE;
    VkPipeline pipeline_blend = VK_NULL_HANDLE;
    // Formula wireframe lines (LINE_LIST, asset_preview_line.*).
    VkPipeline pipeline_line = VK_NULL_HANDLE;
    VkPipeline pipeline_face_tess = VK_NULL_HANDLE;
    // 0 = not tried, 1 = available, -1 = unavailable (fragment fallback).
    int tessellation_state = 0;

    explicit ScenePass(VkDevice owner) : device(owner) {}
    ~ScenePass() {
        reset_frame();
        for (auto* p : {&pipeline_opaque, &pipeline_double, &pipeline_outline,
                        &pipeline_blend, &pipeline_line, &pipeline_face_tess})
            if (*p) vkDestroyPipeline(device, *p, nullptr);
        if (layout) vkDestroyPipelineLayout(device, layout, nullptr);
        if (set_layout) vkDestroyDescriptorSetLayout(device, set_layout, nullptr);
        if (vert) vkDestroyShaderModule(device, vert, nullptr);
        if (frag) vkDestroyShaderModule(device, frag, nullptr);
        if (line_vert) vkDestroyShaderModule(device, line_vert, nullptr);
        if (line_frag) vkDestroyShaderModule(device, line_frag, nullptr);
        if (face_vert) vkDestroyShaderModule(device, face_vert, nullptr);
        if (face_tesc) vkDestroyShaderModule(device, face_tesc, nullptr);
        if (face_tese) vkDestroyShaderModule(device, face_tese, nullptr);
    }
    void reset_frame() {
        if (framebuffer) vkDestroyFramebuffer(device, framebuffer, nullptr);
        if (pass) vkDestroyRenderPass(device, pass, nullptr);
        if (depth_view) vkDestroyImageView(device, depth_view, nullptr);
        if (depth) vkDestroyImage(device, depth, nullptr);
        if (depth_memory) vkFreeMemory(device, depth_memory, nullptr);
        framebuffer = VK_NULL_HANDLE;
        pass = VK_NULL_HANDLE;
        depth_view = VK_NULL_HANDLE;
        depth = VK_NULL_HANDLE;
        depth_memory = VK_NULL_HANDLE;
    }

    void create_depth(pictor::VulkanContext& vk, VkExtent2D extent) {
        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = VK_FORMAT_D16_UNORM;
        image.extent = {extent.width, extent.height, 1};
        image.mipLevels = image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        check(vkCreateImage(device, &image, nullptr, &depth), "could not create preview depth image");
        VkMemoryRequirements needed{};
        vkGetImageMemoryRequirements(device, depth, &needed);
        VkMemoryAllocateInfo memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        memory.allocationSize = needed.size;
        memory.memoryTypeIndex = memory_type(vk, needed.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(device, &memory, nullptr, &depth_memory), "could not allocate preview depth memory");
        check(vkBindImageMemory(device, depth, depth_memory, 0), "could not bind preview depth memory");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = depth;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = image.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(device, &view, nullptr, &depth_view), "could not create preview depth view");
    }

    void create_pass(pictor::VulkanContext& vk, uint32_t index, VkExtent2D extent) {
        VkAttachmentDescription attachments[2]{};
        for (auto& a : attachments) {
            a.samples = VK_SAMPLE_COUNT_1_BIT;
            a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            a.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
            a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        attachments[0].format = vk.swapchain_format();
        attachments[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachments[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        attachments[1].format = VK_FORMAT_D16_UNORM;
        attachments[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        const VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        const VkAttachmentReference depth_ref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription subpass{};
        subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        subpass.colorAttachmentCount = 1;
        subpass.pColorAttachments = &color;
        subpass.pDepthStencilAttachment = &depth_ref;
        VkSubpassDependency dependency{};
        dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
        dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dependency.dstStageMask = dependency.srcStageMask;
        dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        info.attachmentCount = 2;
        info.pAttachments = attachments;
        info.subpassCount = 1;
        info.pSubpasses = &subpass;
        info.dependencyCount = 1;
        info.pDependencies = &dependency;
        check(vkCreateRenderPass(device, &info, nullptr, &pass), "could not create preview render pass");
        const VkImageView views[] = {vk.swapchain_image_views().at(index), depth_view};
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = pass;
        fb.attachmentCount = 2;
        fb.pAttachments = views;
        fb.width = extent.width;
        fb.height = extent.height;
        fb.layers = 1;
        check(vkCreateFramebuffer(device, &fb, nullptr, &framebuffer), "could not create preview framebuffer");
    }

    void load_shader(const std::filesystem::path& path, VkShaderModule& module) {
        const auto bytes = read_bounded(path, 256 * 1024);
        if (!bytes || bytes->empty() || bytes->size() % sizeof(uint32_t)) {
            throw std::runtime_error("invalid preview shader binary");
        }
        std::vector<uint32_t> words(bytes->size() / sizeof(uint32_t));
        std::memcpy(words.data(), bytes->data(), bytes->size());
        VkShaderModuleCreateInfo info{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        info.codeSize = bytes->size();
        info.pCode = words.data();
        check(vkCreateShaderModule(device, &info, nullptr, &module), "could not load preview shader");
    }

    // Mesh pipelines (triangle list, PreviewVertex) and the formula line
    // pipeline (LINE_LIST, FormulaLineVertex) share everything else: same
    // descriptor set layout (frame UBO at binding 0; the line shaders do
    // not declare the sampler or the push constants, which Vulkan allows)
    // and the same render pass.
    VkPipeline make_pipeline(VkCullModeFlags cull, bool blend, bool depth_write,
                             bool lines = false, bool tessellated = false) {
        VkPipelineShaderStageCreateInfo stages[4]{};
        stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = lines ? line_vert : (tessellated ? face_vert : vert);
        stages[0].pName = "main";
        stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = lines ? line_frag : frag;
        stages[1].pName = "main";
        if (tessellated) {
            stages[2].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[2].stage = VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
            stages[2].module = face_tesc;
            stages[2].pName = "main";
            stages[3].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
            stages[3].stage = VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
            stages[3].module = face_tese;
            stages[3].pName = "main";
        }

        VkVertexInputBindingDescription binding{};
        binding.stride = lines ? sizeof(FormulaLineVertex) : sizeof(PreviewVertex);
        const VkVertexInputAttributeDescription mesh_attributes[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(PreviewVertex, position)},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(PreviewVertex, normal)},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(PreviewVertex, color)},
            {3, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(PreviewVertex, uv)},
            {4, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(PreviewVertex, outline)},
        };
        const VkVertexInputAttributeDescription line_attributes[] = {
            {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(FormulaLineVertex, position)},
            {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(FormulaLineVertex, color)},
        };
        VkPipelineVertexInputStateCreateInfo vertex_input{
            VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
        vertex_input.vertexBindingDescriptionCount = 1;
        vertex_input.pVertexBindingDescriptions = &binding;
        vertex_input.vertexAttributeDescriptionCount = lines ? 2 : 5;
        vertex_input.pVertexAttributeDescriptions =
            lines ? line_attributes : mesh_attributes;

        VkPipelineInputAssemblyStateCreateInfo assembly{
            VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
        assembly.topology = lines ? VK_PRIMITIVE_TOPOLOGY_LINE_LIST
                            : tessellated ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST
                                          : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        VkPipelineTessellationStateCreateInfo tessellation{
            VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
        tessellation.patchControlPoints = 3;

        VkPipelineViewportStateCreateInfo viewport{
            VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
        viewport.viewportCount = 1;
        viewport.scissorCount = 1;

        VkPipelineRasterizationStateCreateInfo raster{
            VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
        raster.polygonMode = VK_POLYGON_MODE_FILL;
        raster.cullMode = cull;
        // The Vulkan Y-flip in the projection reverses winding, so glTF
        // counter-clockwise front faces arrive clockwise in framebuffer space.
        raster.frontFace = VK_FRONT_FACE_CLOCKWISE;
        raster.lineWidth = 1.0f;

        VkPipelineMultisampleStateCreateInfo multisample{
            VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
        multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo depth_state{
            VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
        depth_state.depthTestEnable = VK_TRUE;
        depth_state.depthWriteEnable = depth_write ? VK_TRUE : VK_FALSE;
        depth_state.depthCompareOp = VK_COMPARE_OP_LESS;

        VkPipelineColorBlendAttachmentState blend_attachment{};
        blend_attachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                                          VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (blend) {
            blend_attachment.blendEnable = VK_TRUE;
            blend_attachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            blend_attachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blend_attachment.colorBlendOp = VK_BLEND_OP_ADD;
            blend_attachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            blend_attachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            blend_attachment.alphaBlendOp = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo blend_state{
            VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
        blend_state.attachmentCount = 1;
        blend_state.pAttachments = &blend_attachment;

        const VkDynamicState dynamic_states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dynamic{
            VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
        dynamic.dynamicStateCount = 2;
        dynamic.pDynamicStates = dynamic_states;

        VkGraphicsPipelineCreateInfo info{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        info.stageCount = tessellated ? 4 : 2;
        info.pStages = stages;
        info.pVertexInputState = &vertex_input;
        info.pInputAssemblyState = &assembly;
        if (tessellated) info.pTessellationState = &tessellation;
        info.pViewportState = &viewport;
        info.pRasterizationState = &raster;
        info.pMultisampleState = &multisample;
        info.pDepthStencilState = &depth_state;
        info.pColorBlendState = &blend_state;
        info.pDynamicState = &dynamic;
        info.layout = layout;
        info.renderPass = pass;
        VkPipeline pipeline = VK_NULL_HANDLE;
        check(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &pipeline),
              "could not create preview pipeline");
        return pipeline;
    }

    void create_pipelines(const std::filesystem::path& shaders) {
        load_shader(shaders / "asset_preview.vert.spv", vert);
        load_shader(shaders / "asset_preview.frag.spv", frag);
        load_shader(shaders / "asset_preview_line.vert.spv", line_vert);
        load_shader(shaders / "asset_preview_line.frag.spv", line_frag);
        VkDescriptorSetLayoutBinding bindings[2]{};
        bindings[0].binding = 0;
        bindings[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        bindings[0].descriptorCount = 1;
        bindings[0].stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT
                               | VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT
                               | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
        bindings[1].binding = 1;
        bindings[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[1].descriptorCount = 1;
        bindings[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
        VkDescriptorSetLayoutCreateInfo set_info{
            VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
        set_info.bindingCount = 2;
        set_info.pBindings = bindings;
        check(vkCreateDescriptorSetLayout(device, &set_info, nullptr, &set_layout),
              "could not create preview descriptor layout");
        VkPushConstantRange push{};
        push.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT
                        | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
        push.offset = 0;
        push.size = sizeof(MaterialPush);
        VkPipelineLayoutCreateInfo info{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        info.setLayoutCount = 1;
        info.pSetLayouts = &set_layout;
        info.pushConstantRangeCount = 1;
        info.pPushConstantRanges = &push;
        check(vkCreatePipelineLayout(device, &info, nullptr, &layout),
              "could not create preview pipeline layout");
        pipeline_opaque = make_pipeline(VK_CULL_MODE_BACK_BIT, false, true);
        pipeline_double = make_pipeline(VK_CULL_MODE_NONE, false, true);
        pipeline_outline = make_pipeline(VK_CULL_MODE_FRONT_BIT, false, true);
        pipeline_blend = make_pipeline(VK_CULL_MODE_NONE, true, false);
        // Depth test + write: the far side of the formula hides itself, so
        // the drawing reads as hidden-line instead of a solid tangle.
        pipeline_line = make_pipeline(VK_CULL_MODE_NONE, false, true, true);
    }

    // Lazily create the tessellated face pipeline on first request
    // (FaceFeatureMode::Tessellated, ?face=2 / T key -- never by default).
    // Any failure -- device without tessellationShader, shader binaries
    // missing from an older build, pipeline creation rejected -- leaves
    // tessellation_state = -1 and the caller draws the face with the
    // regular pipeline; the fragment SDF face is identical either way, so
    // the fallback is purely the loss of displacement detail. Note: the
    // feature must also be *enabled* at device creation (Pictor's side);
    // if it is supported but not enabled, pipeline creation is where that
    // surfaces on most drivers, and the fallback covers it.
    bool ensure_tessellation(pictor::VulkanContext& vk,
                             const std::filesystem::path& shaders) {
        if (tessellation_state != 0) return tessellation_state > 0;
        tessellation_state = -1;
        try {
            VkPhysicalDeviceFeatures features{};
            vkGetPhysicalDeviceFeatures(vk.physical_device(), &features);
            if (!features.tessellationShader)
                throw std::runtime_error("tessellationShader not supported");
            load_shader(shaders / "asset_preview_face.vert.spv", face_vert);
            load_shader(shaders / "asset_preview_face.tesc.spv", face_tesc);
            load_shader(shaders / "asset_preview_face.tese.spv", face_tese);
            // No culling: generated-patch winding vs the projection Y-flip
            // is unverified on real hardware, and depth resolves the far
            // side; the outline pass keeps the silhouette.
            pipeline_face_tess =
                make_pipeline(VK_CULL_MODE_NONE, false, true, false, true);
            tessellation_state = 1;
        } catch (const std::exception& error) {
            std::fprintf(stderr,
                         "[asset_import] face tessellation unavailable (%s); "
                         "fragment SDF face only\n",
                         error.what());
        }
        return tessellation_state > 0;
    }
};

void copy_frame(VkCommandBuffer cmd, VkImage image, VkBuffer target, VkExtent2D extent) {
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, 1, &region);
    std::swap(barrier.oldLayout, barrier.newLayout);
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = 0;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
}

std::string thumbnail(const uint8_t* source, VkExtent2D extent, VkFormat format) {
    constexpr std::size_t side = 192;
    const bool bgra = format == VK_FORMAT_B8G8R8A8_SRGB || format == VK_FORMAT_B8G8R8A8_UNORM;
    if (!bgra && format != VK_FORMAT_R8G8B8A8_SRGB && format != VK_FORMAT_R8G8B8A8_UNORM) {
        throw std::runtime_error("unsupported Visus capture pixel format");
    }
    std::vector<uint8_t> rgba(side * side * 4);
    for (std::size_t y = 0; y < side; ++y) for (std::size_t x = 0; x < side; ++x) {
        const auto* pixel = source + (y * extent.height / side * extent.width + x * extent.width / side) * 4;
        auto* dst = rgba.data() + (y * side + x) * 4;
        dst[0] = pixel[bgra ? 2 : 0];
        dst[1] = pixel[1];
        dst[2] = pixel[bgra ? 0 : 2];
        dst[3] = 255;
    }
    const auto encoded = ergo::custos::detail::encode_png_rgba8(rgba.data(), side, side);
    return {encoded.begin(), encoded.end()};
}

} // namespace

struct PreviewRenderer::Impl {
    pictor::VulkanContext& vk;
    std::filesystem::path shaders;
    ScenePass scene;
    Buffer mesh;
    Buffer formula_mesh;  // FormulaLineVertex segment pairs, cached below
    Buffer frame_ubo;
    Buffer staging;
    Buffer readback;
    VkSampler sampler = VK_NULL_HANDLE;
    VkDescriptorPool pool = VK_NULL_HANDLE;
    std::vector<GpuTexture> textures; // index 0 = dummy, then scene textures
    std::uint64_t scene_revision = 0;
    // Formula wireframe cache: built lazily on first formula-mode frame of
    // a scene revision (generation is ~1 s on the reference models) and
    // reused across mode switches; UINT64_MAX = not built for any scene.
    std::uint64_t formula_revision = UINT64_MAX;
    std::uint32_t formula_vertex_count = 0;
    VkDeviceSize mesh_bytes = 0;
    VkDeviceSize readback_bytes = 0;
    uint32_t frame_index = UINT32_MAX;
    VkExtent2D frame_extent{0, 0};

    Impl(pictor::VulkanContext& context, std::filesystem::path shader_dir)
        : vk(context), shaders(std::move(shader_dir)), scene(context.device()),
          mesh(context.device()), formula_mesh(context.device()),
          frame_ubo(context.device()),
          staging(context.device()), readback(context.device()) {}
    ~Impl() {
        textures.clear();
        if (pool) vkDestroyDescriptorPool(vk.device(), pool, nullptr);
        if (sampler) vkDestroySampler(vk.device(), sampler, nullptr);
    }

    void ensure_sampler_and_pool() {
        if (!sampler) {
            VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
            info.magFilter = VK_FILTER_LINEAR;
            info.minFilter = VK_FILTER_LINEAR;
            info.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            info.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            info.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
            check(vkCreateSampler(vk.device(), &info, nullptr, &sampler),
                  "could not create preview sampler");
        }
        if (!pool) {
            VkDescriptorPoolSize sizes[2]{};
            sizes[0] = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 64};
            sizes[1] = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64};
            VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
            info.maxSets = 64;
            info.poolSizeCount = 2;
            info.pPoolSizes = sizes;
            check(vkCreateDescriptorPool(vk.device(), &info, nullptr, &pool),
                  "could not create preview descriptor pool");
        }
        if (!frame_ubo.buffer)
            frame_ubo.create(vk, sizeof(PreviewFrame), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    }

    // Upload one texture through a staging buffer. Runs outside a frame;
    // the previous draw waited on its fence, so the queue is idle.
    GpuTexture upload_texture(const PreviewTexture& source) {
        GpuTexture texture(vk.device());
        const uint32_t width = static_cast<uint32_t>(std::max(source.width, 1));
        const uint32_t height = static_cast<uint32_t>(std::max(source.height, 1));
        const VkDeviceSize bytes = VkDeviceSize(width) * height * 4;
        staging.reset();
        staging.create(vk, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
        if (source.rgba.size() >= bytes)
            std::memcpy(staging.mapped, source.rgba.data(), static_cast<std::size_t>(bytes));
        else
            std::memset(staging.mapped, 0xff, static_cast<std::size_t>(bytes));

        VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        image.imageType = VK_IMAGE_TYPE_2D;
        image.format = VK_FORMAT_R8G8B8A8_SRGB; // hardware sRGB decode on sample
        image.extent = {width, height, 1};
        image.mipLevels = image.arrayLayers = 1;
        image.samples = VK_SAMPLE_COUNT_1_BIT;
        image.tiling = VK_IMAGE_TILING_OPTIMAL;
        image.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        check(vkCreateImage(vk.device(), &image, nullptr, &texture.image),
              "could not create preview texture");
        VkMemoryRequirements needed{};
        vkGetImageMemoryRequirements(vk.device(), texture.image, &needed);
        VkMemoryAllocateInfo memory{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        memory.allocationSize = needed.size;
        memory.memoryTypeIndex = memory_type(vk, needed.memoryTypeBits,
                                             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        check(vkAllocateMemory(vk.device(), &memory, nullptr, &texture.memory),
              "could not allocate preview texture");
        check(vkBindImageMemory(vk.device(), texture.image, texture.memory, 0),
              "could not bind preview texture");
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = texture.image;
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = image.format;
        view.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        check(vkCreateImageView(vk.device(), &view, nullptr, &texture.view),
              "could not create preview texture view");

        const auto cmd = vk.command_buffers().front();
        check(vkResetCommandBuffer(cmd, 0), "could not reset preview upload commands");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(vkBeginCommandBuffer(cmd, &begin), "could not begin preview upload");
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        barrier.image = texture.image;
        barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {width, height, 1};
        vkCmdCopyBufferToImage(cmd, staging.buffer, texture.image,
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
        barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
        vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, 0, 0, nullptr, 0, nullptr,
                             1, &barrier);
        check(vkEndCommandBuffer(cmd), "could not end preview upload");
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        check(vkQueueSubmit(vk.graphics_queue(), 1, &submit, VK_NULL_HANDLE),
              "could not submit preview upload");
        vk.device_wait_idle();

        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool = pool;
        alloc.descriptorSetCount = 1;
        alloc.pSetLayouts = &scene.set_layout;
        check(vkAllocateDescriptorSets(vk.device(), &alloc, &texture.set),
              "could not allocate preview descriptor set");
        VkDescriptorBufferInfo buffer_info{frame_ubo.buffer, 0, sizeof(PreviewFrame)};
        VkDescriptorImageInfo image_info{sampler, texture.view,
                                         VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet writes[2]{};
        writes[0].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet = texture.set;
        writes[0].dstBinding = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo = &buffer_info;
        writes[1].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet = texture.set;
        writes[1].dstBinding = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[1].pImageInfo = &image_info;
        vkUpdateDescriptorSets(vk.device(), 2, writes, 0, nullptr);
        return texture;
    }

    // Build (once per scene revision) and upload the formula wireframe.
    // Runs outside a frame; the previous draw waited on its fence.
    void ensure_formula(const PreviewScene& model, std::uint64_t revision) {
        if (formula_revision == revision) return;
        const FormulaWireframe formula = build_formula_wireframe(model);
        const auto& stats = formula.stats;
        std::fprintf(stderr,
                     "[asset_import] formula wireframe: %zu params (%.1f KiB f32), "
                     "%zu lobes, %zu segments, contour RMS %.2f mm, "
                     "open contours excluded %zu, generated in %.2f s\n",
                     stats.parameter_count, stats.parameter_bytes_f32 / 1024.0,
                     stats.lobe_count, stats.segment_count,
                     stats.contour_rms_m * 1000.0, stats.open_contours,
                     stats.generation_seconds);
        formula_vertex_count =
            static_cast<std::uint32_t>(formula.vertices.size());
        formula_mesh.reset();
        if (!formula.vertices.empty()) {
            const auto bytes = lorica::checked_multiply(
                formula.vertices.size(), sizeof(FormulaLineVertex));
            if (!bytes || !*bytes)
                throw std::runtime_error("invalid formula wireframe size");
            formula_mesh.create(vk, *bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
            std::memcpy(formula_mesh.mapped, formula.vertices.data(), *bytes);
        }
        formula_revision = revision;
    }

    void rebuild_scene(const PreviewScene& model) {
        formula_revision = UINT64_MAX;  // stale formula for the old scene
        formula_vertex_count = 0;
        const auto bytes = lorica::checked_multiply(model.vertices.size(), sizeof(PreviewVertex));
        if (!bytes || !*bytes) throw std::runtime_error("invalid preview mesh size");
        mesh.reset();
        mesh.create(vk, *bytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        std::memcpy(mesh.mapped, model.vertices.data(), *bytes);
        mesh_bytes = *bytes;
        textures.clear();
        if (pool) vkResetDescriptorPool(vk.device(), pool, 0);
        PreviewTexture dummy;
        dummy.width = dummy.height = 1;
        dummy.rgba = {255, 255, 255, 255};
        textures.push_back(upload_texture(dummy));
        for (const auto& texture : model.textures) textures.push_back(upload_texture(texture));
    }
};

PreviewRenderer::PreviewRenderer(pictor::VulkanContext& vk, std::filesystem::path shaders)
    : impl_(std::make_unique<Impl>(vk, std::move(shaders))) {}
PreviewRenderer::~PreviewRenderer() = default;

std::string PreviewRenderer::draw(const PreviewScene& model, std::uint64_t scene_revision,
                                  const PreviewFrame& frame_in, bool capture) {
    auto& impl = *impl_;
    auto& vk = impl.vk;
    auto image = vk.acquire_frame();
    if (!image.has_image() && image.swapchain_recreated) image = vk.acquire_frame();
    if (!image.has_image()) throw std::runtime_error("could not acquire preview swapchain image");
    const auto index = image.image_index;
    const auto extent = vk.swapchain_extent();
    const auto format = vk.swapchain_format();
    if (!extent.width || !extent.height || extent.width > 4096 || extent.height > 4096) {
        throw std::runtime_error("Visus preview framebuffer exceeds size limit");
    }
    impl.ensure_sampler_and_pool();
    auto& scene = impl.scene;
    if (impl.frame_index != index || impl.frame_extent.width != extent.width ||
        impl.frame_extent.height != extent.height) {
        scene.reset_frame();
        scene.create_depth(vk, extent);
        scene.create_pass(vk, index, extent);
        impl.frame_index = index;
        impl.frame_extent = extent;
    }
    if (!scene.pipeline_opaque) scene.create_pipelines(impl.shaders);
    // The previous draw waited on its fence, so cached resources are idle.
    if (impl.scene_revision != scene_revision || impl.textures.empty()) {
        impl.rebuild_scene(model);
        impl.scene_revision = scene_revision;
    }
    const auto display_mode = static_cast<PreviewDisplayMode>(
        static_cast<int>(frame_in.pose2[2] + 0.5f));
    if (preview_formula_enabled(display_mode))
        impl.ensure_formula(model, scene_revision);
    if (capture) {
        const VkDeviceSize needed = VkDeviceSize(extent.width) * extent.height * 4;
        if (impl.readback_bytes != needed) {
            impl.readback.reset();
            impl.readback.create(vk, needed, VK_BUFFER_USAGE_TRANSFER_DST_BIT);
            impl.readback_bytes = needed;
        }
    }
    PreviewFrame frame = frame_in;
    // Manual sRGB encode only when the swapchain will not do it for us.
    const bool srgb_swapchain = format == VK_FORMAT_B8G8R8A8_SRGB ||
                                format == VK_FORMAT_R8G8B8A8_SRGB;
    frame.misc[3] = srgb_swapchain ? 0.0f : 1.0f;
    frame.misc[0] = static_cast<float>(std::min(extent.width, extent.height));
    std::memcpy(impl.frame_ubo.mapped, &frame, sizeof(frame));

    const auto cmd = vk.command_buffers().at(index);
    check(vkResetCommandBuffer(cmd, 0), "could not reset preview command buffer");
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    check(vkBeginCommandBuffer(cmd, &begin), "could not begin preview commands");
    VkClearValue clear[2]{};
    // Reference viewer background is a light blue-grey gradient
    // (#D5E2E9 -> #EFF6F9); a single clear colour at its midpoint stands in
    // for it here (linear values for the sRGB swapchain).
    clear[0].color = {{kPreviewWireFillBackground[0], kPreviewWireFillBackground[1],
                       kPreviewWireFillBackground[2], 1.f}};
    clear[1].depthStencil.depth = 1.f;
    VkRenderPassBeginInfo pass{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    pass.renderPass = scene.pass;
    pass.framebuffer = scene.framebuffer;
    pass.renderArea = {{0, 0}, extent};
    pass.clearValueCount = 2;
    pass.pClearValues = clear;
    vkCmdBeginRenderPass(cmd, &pass, VK_SUBPASS_CONTENTS_INLINE);
    const auto side = static_cast<float>(std::min(extent.width, extent.height));
    const VkViewport viewport{(extent.width - side) / 2, (extent.height - side) / 2, side, side, 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &pass.renderArea);
    // End the pass, submit, present, and read back the capture if asked.
    // Shared by the formula-line path and the mesh path below.
    const auto finish = [&]() -> std::string {
        vkCmdEndRenderPass(cmd);
        if (capture) copy_frame(cmd, vk.swapchain_images().at(index), impl.readback.buffer, extent);
        check(vkEndCommandBuffer(cmd), "could not end preview commands");
        const auto ready = vk.image_available_semaphore();
        const auto rendered = vk.render_finished_semaphore();
        const auto fence = vk.in_flight_fence();
        const VkPipelineStageFlags wait = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.waitSemaphoreCount = 1;
        submit.pWaitSemaphores = &ready;
        submit.pWaitDstStageMask = &wait;
        submit.commandBufferCount = 1;
        submit.pCommandBuffers = &cmd;
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &rendered;
        check(vkResetFences(vk.device(), 1, &fence), "could not reset preview fence");
        check(vkQueueSubmit(vk.graphics_queue(), 1, &submit, fence), "could not submit preview commands");
        const auto finished = vkWaitForFences(vk.device(), 1, &fence, VK_TRUE, UINT64_MAX);
        if (finished != VK_SUCCESS) vk.device_wait_idle();
        check(finished, "Visus preview did not finish");
        const auto present = vk.present_frame(index);
        if (present.status != pictor::FrameStatus::Ready && !present.swapchain_recreated) {
            throw std::runtime_error("could not present Visus preview");
        }
        if (present.swapchain_recreated) {
            scene.reset_frame();
            impl.frame_index = UINT32_MAX;
        }
        return capture ? thumbnail(static_cast<const uint8_t*>(impl.readback.mapped), extent, format)
                       : std::string{};
    };
    VkDeviceSize offset = 0;
    if (preview_formula_enabled(display_mode)) {
        // Formula wireframe only: no mesh, no outline. The line shader
        // applies the same pose deformation as the mesh vertex shader.
        // The dummy texture's set carries the frame UBO (binding 0); the
        // line shaders declare neither the sampler nor push constants.
        if (impl.formula_vertex_count > 0) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                              scene.pipeline_line);
            vkCmdBindVertexBuffers(cmd, 0, 1, &impl.formula_mesh.buffer,
                                   &offset);
            const auto set = impl.textures.front().set;
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    scene.layout, 0, 1, &set, 0, nullptr);
            vkCmdDraw(cmd, impl.formula_vertex_count, 1, 0, 0);
        }
        return finish();
    }
    vkCmdBindVertexBuffers(cmd, 0, 1, &impl.mesh.buffer, &offset);

    const auto draw_range = [&](const PreviewDraw& range, bool outline_pass) {
        const auto& material = model.materials.at(static_cast<std::size_t>(range.material));
        const std::size_t texture_index = material.texture >= 0
            ? static_cast<std::size_t>(material.texture) + 1 : 0;
        const auto set = impl.textures.at(std::min(texture_index, impl.textures.size() - 1)).set;
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scene.layout, 0, 1,
                                &set, 0, nullptr);
        const auto push = material_push(material, outline_pass);
        vkCmdPushConstants(cmd, scene.layout,
                           VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT
                               | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT,
                           0, sizeof(push), &push);
        vkCmdDraw(cmd, range.count, 1, range.first, 0);
    };

    // Outline pass first (back faces pushed out; the main pass covers the
    // interior), then opaque, then transparent. Display modes
    // (frame.pose2[2], PreviewDisplayMode): cel and cel+wire keep the
    // outline pass; wireframe alone skips it -- the barycentric lines
    // already carry the silhouette, and the pushed-out back faces would
    // double-draw as a halo. The formula mode returned above.
    if (preview_outline_enabled(display_mode)) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scene.pipeline_outline);
        for (const auto& range : model.draws) {
            const auto& material = model.materials.at(static_cast<std::size_t>(range.material));
            if (material.has_line && !material.transparent) draw_range(range, true);
        }
    }
    // Tessellated face draws (only when explicitly requested and the
    // pipeline could be created; otherwise the regular pipeline + fragment
    // SDF face). Transparent/outline passes always use the regular path.
    const bool face_tess = frame.face0[0] > 1.5f
                        && scene.ensure_tessellation(vk, impl.shaders);
    VkPipeline bound = VK_NULL_HANDLE;
    for (const auto& range : model.draws) {
        const auto& material = model.materials.at(static_cast<std::size_t>(range.material));
        if (material.transparent) continue;
        const auto pipeline = face_tess && material.face
            ? scene.pipeline_face_tess
            : material.double_sided ? scene.pipeline_double
                                    : scene.pipeline_opaque;
        if (pipeline != bound) {
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
            bound = pipeline;
        }
        draw_range(range, false);
    }
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, scene.pipeline_blend);
    for (const auto& range : model.draws) {
        const auto& material = model.materials.at(static_cast<std::size_t>(range.material));
        if (material.transparent) draw_range(range, false);
    }
    return finish();
}

} // namespace ergo::studio::plugins::asset_import
