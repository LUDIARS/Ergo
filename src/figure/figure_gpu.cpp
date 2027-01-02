#include "figure_gpu.h"

#include <initializer_list>

namespace ergo::figure::detail {

bool Gpu::memory(const VkMemoryRequirements& need, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback, VkDeviceMemory& out) const {
    VkPhysicalDeviceMemoryProperties props;
    vkGetPhysicalDeviceMemoryProperties(physical, &props);
    for (const VkMemoryPropertyFlags flags : {want, fallback})
        for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i) {
            if (!(need.memoryTypeBits & (1u << i)) || (props.memoryTypes[i].propertyFlags & flags) != flags) continue;
            VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            info.allocationSize  = need.size;
            info.memoryTypeIndex = i;
            if (vkAllocateMemory(device, &info, nullptr, &out) == VK_SUCCESS) return true;
        }
    return false;
}

bool Gpu::buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host, GpuBuffer& out) const {
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size  = size;
    info.usage = usage;
    if (vkCreateBuffer(device, &info, nullptr, &out.buffer) != VK_SUCCESS) return false;
    VkMemoryRequirements need;
    vkGetBufferMemoryRequirements(device, out.buffer, &need);
    const VkMemoryPropertyFlags shared = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    const bool ok = host ? memory(need, shared, shared, out.memory) : memory(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, out.memory);
    if (!ok || vkBindBufferMemory(device, out.buffer, out.memory, 0) != VK_SUCCESS ||
        (host && vkMapMemory(device, out.memory, 0, VK_WHOLE_SIZE, 0, &out.mapped) != VK_SUCCESS)) {
        free(out);
        return false;
    }
    out.size = size;
    return true;
}

bool Gpu::image(std::uint32_t w, std::uint32_t h, std::uint32_t levels, VkSampleCountFlagBits samples, VkFormat format,
                VkImageUsageFlags usage, VkImageAspectFlags aspect, GpuImage& out) const {
    VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    info.imageType   = VK_IMAGE_TYPE_2D;
    info.format      = format;
    info.extent      = {w, h, 1};
    info.mipLevels   = levels;
    info.arrayLayers = 1;
    info.samples     = samples;
    info.tiling      = VK_IMAGE_TILING_OPTIMAL;
    info.usage       = usage;
    if (vkCreateImage(device, &info, nullptr, &out.image) != VK_SUCCESS) return false;
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(device, out.image, &need);
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.viewType         = VK_IMAGE_VIEW_TYPE_2D;
    view.format           = format;
    view.subresourceRange = {aspect, 0, levels, 0, 1};
    bool ok = memory(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, out.memory) && vkBindImageMemory(device, out.image, out.memory, 0) == VK_SUCCESS;
    view.image = out.image;
    ok = ok && vkCreateImageView(device, &view, nullptr, &out.view) == VK_SUCCESS;
    if (!ok) free(out);
    out.levels = levels;
    return ok;
}

void Gpu::free(GpuBuffer& b) const {
    if (b.buffer) vkDestroyBuffer(device, b.buffer, nullptr);
    if (b.memory) vkFreeMemory(device, b.memory, nullptr);
    b = {};
}

void Gpu::free(GpuImage& i) const {
    if (i.view) vkDestroyImageView(device, i.view, nullptr);
    if (i.image) vkDestroyImage(device, i.image, nullptr);
    if (i.memory) vkFreeMemory(device, i.memory, nullptr);
    i = {};
}

VkCommandBuffer Gpu::begin() const {
    VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    info.commandPool        = pool;
    info.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    info.commandBufferCount = 1;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    if (vkAllocateCommandBuffers(device, &info, &cmd) != VK_SUCCESS) return VK_NULL_HANDLE;
    VkCommandBufferBeginInfo b{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    b.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    if (vkBeginCommandBuffer(cmd, &b) != VK_SUCCESS) {
        vkFreeCommandBuffers(device, pool, 1, &cmd);
        return VK_NULL_HANDLE;
    }
    return cmd;
}

bool Gpu::finish(VkCommandBuffer cmd) const {
    bool ok = vkEndCommandBuffer(cmd) == VK_SUCCESS;
    VkFence fence = VK_NULL_HANDLE;
    const VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    ok = ok && vkCreateFence(device, &fi, nullptr, &fence) == VK_SUCCESS;
    if (ok) {
        VkSubmitInfo s{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        s.commandBufferCount = 1;
        s.pCommandBuffers    = &cmd;
        ok = vkQueueSubmit(queue, 1, &s, fence) == VK_SUCCESS && vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX) == VK_SUCCESS;
    }
    if (fence) vkDestroyFence(device, fence, nullptr);
    vkFreeCommandBuffers(device, pool, 1, &cmd);
    return ok;
}

void Gpu::barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, std::uint32_t level, std::uint32_t levels,
                  VkImageLayout from, VkImageLayout to, VkPipelineStageFlags src_stage, VkAccessFlags src,
                  VkPipelineStageFlags dst_stage, VkAccessFlags dst) {
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask       = src;
    b.dstAccessMask       = dst;
    b.oldLayout           = from;
    b.newLayout           = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image               = image;
    b.subresourceRange    = {aspect, level, levels, 0, 1};
    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

}  // namespace ergo::figure::detail
