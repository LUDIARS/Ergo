/// OverlayCapture: reads the swapchain image before the overlay pass (§5.2).
#include "ergo/live_review/overlay_capture.h"

#include <cstdio>
#include <utility>

#include "capture_queue.h"
#include "ergo/render/frame_composer.h"
#include "ergo/render/render_context.h"
#include "frame_pixels.h"
#include "pictor/surface/vulkan_context.h"

namespace ergo::live_review {

namespace {

/// A host-visible buffer the swapchain image is copied into.
struct ReadBuffer {
    VkDevice       device = VK_NULL_HANDLE;
    VkBuffer       buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize   size   = 0;

    void release() {
        if (device == VK_NULL_HANDLE) return;
        if (buffer != VK_NULL_HANDLE) vkDestroyBuffer(device, buffer, nullptr);
        if (memory != VK_NULL_HANDLE) vkFreeMemory(device, memory, nullptr);
        buffer = VK_NULL_HANDLE;
        memory = VK_NULL_HANDLE;
        size   = 0;
    }

    bool ensure(VkPhysicalDevice physical, VkDevice dev, VkDeviceSize bytes) {
        if (buffer != VK_NULL_HANDLE && size >= bytes && device == dev) return true;
        release();
        device = dev;
        VkBufferCreateInfo info{};
        info.sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        info.size        = bytes;
        info.usage       = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vkCreateBuffer(device, &info, nullptr, &buffer) != VK_SUCCESS) return false;
        VkMemoryRequirements req{};
        vkGetBufferMemoryRequirements(device, buffer, &req);
        VkPhysicalDeviceMemoryProperties props{};
        vkGetPhysicalDeviceMemoryProperties(physical, &props);
        const VkMemoryPropertyFlags want = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        std::uint32_t type = UINT32_MAX;
        for (std::uint32_t i = 0; i < props.memoryTypeCount; ++i) {
            if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & want) == want) {
                type = i;
                break;
            }
        }
        if (type == UINT32_MAX) {
            release();
            return false;
        }
        VkMemoryAllocateInfo alloc{};
        alloc.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        alloc.allocationSize  = req.size;
        alloc.memoryTypeIndex = type;
        if (vkAllocateMemory(device, &alloc, nullptr, &memory) != VK_SUCCESS ||
            vkBindBufferMemory(device, buffer, memory, 0) != VK_SUCCESS) {
            release();
            return false;
        }
        size = bytes;
        return true;
    }
};

void image_barrier(VkCommandBuffer cmd, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags src_access,
                   VkAccessFlags dst_access, VkPipelineStageFlags src_stage, VkPipelineStageFlags dst_stage) {
    VkImageMemoryBarrier b{};
    b.sType                       = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    b.oldLayout                   = from;
    b.newLayout                   = to;
    b.srcAccessMask               = src_access;
    b.dstAccessMask               = dst_access;
    b.srcQueueFamilyIndex         = VK_QUEUE_FAMILY_IGNORED;
    b.dstQueueFamilyIndex         = VK_QUEUE_FAMILY_IGNORED;
    b.image                       = image;
    b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    b.subresourceRange.levelCount = 1;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(cmd, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &b);
}

void pre_pass_hook(VkCommandBuffer cmd, std::uint32_t image_index, const render::FrameContext&, void* user) {
    static_cast<OverlayCapture*>(user)->record_copy(cmd, image_index);
}

void post_present_hook(std::uint32_t, const render::FrameContext&, void* user) {
    static_cast<OverlayCapture*>(user)->deliver();
}

} // namespace

struct OverlayCapture::Impl {
    render::RenderContext& ctx;
    CaptureOptions         options;
    detail::CaptureQueue   queue;
    ReadBuffer             read;
    bool                   recorded = false;
    VkExtent2D             extent{};
    detail::SwapchainOrder order = detail::SwapchainOrder::Unsupported;

    Impl(render::RenderContext& c, CaptureOptions o) : ctx(c), options(o) {}
};

OverlayCapture::OverlayCapture(render::RenderContext& ctx, CaptureOptions options)
    : impl_(std::make_unique<Impl>(ctx, options)) {}

OverlayCapture::~OverlayCapture() { shutdown(); }

void OverlayCapture::request(std::function<void(std::optional<Image>)> done) {
    if (!impl_->options.swapchain_transfer_src) {
        if (done) done(std::nullopt);  // the swapchain cannot be read: no image, at once
        return;
    }
    impl_->queue.request(std::move(done));
}

void OverlayCapture::install(render::FrameComposer& composer, std::size_t overlay_pass_index) {
    composer.set_pre_pass_hook(overlay_pass_index, pre_pass_hook, this);
    composer.set_post_present_hook(post_present_hook, this);
}

void OverlayCapture::record_copy(VkCommandBuffer cmd, std::uint32_t image_index) {
    Impl& m = *impl_;
    if (m.recorded || !m.queue.consume_request()) return;
    pictor::VulkanContext* vk = m.ctx.vk;
    if (!vk || image_index >= vk->swapchain_images().size()) {
        m.queue.publish_failure();
        return;
    }
    m.extent = vk->swapchain_extent();
    m.order  = detail::swapchain_order(static_cast<std::int32_t>(vk->swapchain_format()));
    const VkDeviceSize bytes = static_cast<VkDeviceSize>(m.extent.width) * m.extent.height * 4;
    if (m.order == detail::SwapchainOrder::Unsupported || bytes == 0 ||
        !m.read.ensure(vk->physical_device(), vk->device(), bytes)) {
        m.queue.publish_failure();
        return;
    }
    const VkImage       image  = vk->swapchain_images()[image_index];
    const VkImageLayout before = m.options.layout_before_overlay;
    image_barrier(cmd, image, before, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_TRANSFER_READ_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT);
    VkBufferImageCopy region{};
    region.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    region.imageSubresource.layerCount = 1;
    region.imageExtent                 = {m.extent.width, m.extent.height, 1};
    vkCmdCopyImageToBuffer(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, m.read.buffer, 1, &region);
    image_barrier(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, before, VK_ACCESS_TRANSFER_READ_BIT,
                  VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                  VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
    m.recorded = true;
}

void OverlayCapture::deliver() {
    Impl& m = *impl_;
    if (!m.recorded) return;
    m.recorded = false;
    pictor::VulkanContext* vk = m.ctx.vk;
    if (!vk || vkQueueWaitIdle(vk->graphics_queue()) != VK_SUCCESS) {
        m.queue.publish_failure();
        return;
    }
    void* mapped = nullptr;
    if (vkMapMemory(m.read.device, m.read.memory, 0, m.read.size, 0, &mapped) != VK_SUCCESS || !mapped) {
        m.queue.publish_failure();
        return;
    }
    const int width  = static_cast<int>(m.extent.width);
    const int height = static_cast<int>(m.extent.height);
    Image image = detail::image_from_swapchain(static_cast<const std::uint8_t*>(mapped), width, height,
                                               static_cast<std::size_t>(width) * 4, m.order);
    vkUnmapMemory(m.read.device, m.read.memory);
    if (image.rgba.empty()) {
        m.queue.publish_failure();
        return;
    }
    m.queue.publish(image);
}

void OverlayCapture::shutdown() {
    impl_->recorded = false;
    impl_->queue.fail_all();
    impl_->read.release();
}

} // namespace ergo::live_review
