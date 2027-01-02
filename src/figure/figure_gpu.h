#pragma once
// Vulkan のバッファと画像の、 確保と片付け。

#include <vulkan/vulkan.h>

#include <cstdint>

namespace ergo::figure::detail {

struct GpuBuffer {
    VkBuffer       buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void*          mapped = nullptr;
    VkDeviceSize   size   = 0;
};

struct GpuImage {
    VkImage        image  = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView    view   = VK_NULL_HANDLE;
    std::uint32_t  levels = 1;
};

struct Gpu {
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice         device   = VK_NULL_HANDLE;
    VkQueue          queue    = VK_NULL_HANDLE;
    VkCommandPool    pool     = VK_NULL_HANDLE;

    bool buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host, GpuBuffer& out) const;
    bool image(std::uint32_t w, std::uint32_t h, std::uint32_t levels, VkSampleCountFlagBits samples, VkFormat format,
               VkImageUsageFlags usage, VkImageAspectFlags aspect, GpuImage& out) const;
    void free(GpuBuffer& b) const;
    void free(GpuImage& i) const;

    /// 1 回だけの命令。 begin が返した物に積み、 finish で送って終わりを待つ。
    VkCommandBuffer begin() const;
    bool            finish(VkCommandBuffer cmd) const;
    static void barrier(VkCommandBuffer cmd, VkImage image, VkImageAspectFlags aspect, std::uint32_t level, std::uint32_t levels,
                        VkImageLayout from, VkImageLayout to, VkPipelineStageFlags src_stage, VkAccessFlags src,
                        VkPipelineStageFlags dst_stage, VkAccessFlags dst);

private:
    bool memory(const VkMemoryRequirements& need, VkMemoryPropertyFlags want, VkMemoryPropertyFlags fallback, VkDeviceMemory& out) const;
};

}  // namespace ergo::figure::detail
