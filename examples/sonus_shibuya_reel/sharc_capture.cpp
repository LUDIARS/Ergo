#include "sharc_capture.h"
#include "camera_route.h"
#include "city_mesh.h"
#include "street_activity.h"
#include <pictor/gi/sharc_executor.h>
#include <pictor/surface/glfw_surface_provider.h>
#include <pictor/surface/vulkan_context.h>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>

// CMake passes the absolute shader directory of the Pictor build; the default is for static analysis.
#ifndef REEL_SHADERS
#define REEL_SHADERS "shaders"
#endif

namespace reel {
namespace {
void check(VkResult result, const char* message) {
    if (result != VK_SUCCESS) throw std::runtime_error(message);
}

struct Readback {
    VkDevice device;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void* data = nullptr;
    ~Readback() {
        if (data) vkUnmapMemory(device, memory);
        if (buffer) vkDestroyBuffer(device, buffer, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
    }
    void initialize(VkPhysicalDevice physical, VkDeviceSize bytes) {
        VkBufferCreateInfo desc{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        desc.size = bytes;
        desc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(device, &desc, nullptr, &buffer), "Cannot create SHaRC readback");
        VkMemoryRequirements required{};
        vkGetBufferMemoryRequirements(device, buffer, &required);
        VkPhysicalDeviceMemoryProperties types{};
        vkGetPhysicalDeviceMemoryProperties(physical, &types);
        constexpr auto properties = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        for (uint32_t i = 0; i < types.memoryTypeCount; ++i) {
            if ((required.memoryTypeBits & (1u << i)) && (types.memoryTypes[i].propertyFlags & properties) == properties) {
                VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                alloc.allocationSize = required.size;
                alloc.memoryTypeIndex = i;
                check(vkAllocateMemory(device, &alloc, nullptr, &memory), "Cannot allocate SHaRC readback");
                check(vkBindBufferMemory(device, buffer, memory, 0), "Cannot bind SHaRC readback");
                check(vkMapMemory(device, memory, 0, bytes, 0, &data), "Cannot map SHaRC readback");
                return;
            }
        }
        throw std::runtime_error("No coherent Vulkan readback memory");
    }
};

using Vec = pictor::float3;
Vec unit(Vec value) {
    const auto length = std::sqrt(value.x*value.x + value.y*value.y + value.z*value.z);
    return {value.x/length, value.y/length, value.z/length};
}
uint8_t srgb(float value) {
    if (!std::isfinite(value) || value <= 0) return 0;
    return static_cast<uint8_t>(255.f * std::pow(value / (1.f + value), 1.f / 2.2f));
}

void read_frame(pictor::VulkanContext& vk, pictor::SharcGpuExecutor& sharc, const Readback& readback,
                StreetActivity& activity, CityMesh& city, double second, float rain, float daylight) {
    const auto& actors = activity.at(second);
    const auto bytes = actors.size() * sizeof(actors[0]);
    if (!bytes || bytes > 65536) throw std::runtime_error("Street animation exceeds Vulkan update capacity");
    struct Command {
        pictor::VulkanContext& context;
        VkCommandBuffer buffer = VK_NULL_HANDLE;
        ~Command() {
            if (buffer) vkFreeCommandBuffers(context.device(), context.command_pool(), 1, &buffer);
        }
    } commands{vk};
    VkCommandBufferAllocateInfo allocation{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocation.commandPool = vk.command_pool();
    allocation.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocation.commandBufferCount = 1;
    check(vkAllocateCommandBuffers(vk.device(), &allocation, &commands.buffer), "Cannot allocate SHaRC commands");
    const auto cmd = commands.buffer;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(vkBeginCommandBuffer(cmd, &begin), "Cannot begin SHaRC commands");
    VkMemoryBarrier ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    vkCmdUpdateBuffer(cmd, sharc.scene_tris_buffer(), VkDeviceSize(activity.first_triangle()) * sizeof(actors[0]),
                      bytes, actors.data());
    city.materials[1].roughness = .74f - .61f*rain;
    city.materials[5].emissive = city.materials[6].emissive = 4.5f * (1-daylight);
    vkCmdUpdateBuffer(cmd, sharc.scene_materials_buffer(), 0,
                      city.materials.size() * sizeof(city.materials.front()), city.materials.data());
    ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0, 1, &ready, 0, nullptr, 0, nullptr);
    sharc.record(cmd);
    ready.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
    ready.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 1, &ready, 0, nullptr, 0, nullptr);
    VkBufferCopy copy{0, 0, sharc.output_size()};
    vkCmdCopyBuffer(cmd, sharc.output_buffer(), readback.buffer, 1, &copy);
    ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    ready.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                         0, 1, &ready, 0, nullptr, 0, nullptr);
    check(vkEndCommandBuffer(cmd), "Cannot finish SHaRC commands");
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    check(vkQueueSubmit(vk.graphics_queue(), 1, &submit, VK_NULL_HANDLE), "Cannot submit SHaRC frame");
    check(vkQueueWaitIdle(vk.graphics_queue()), "Cannot read completed SHaRC frame");
}
}

void capture_video(const std::filesystem::path& city_path, const std::filesystem::path& output,
                   uint32_t width, uint32_t height, FrameRange range,
                   const std::filesystem::path& sound_paths) {
    auto city = load_city(city_path);
    float ground = 0;
    float nearest = 1e20f;
    for (size_t i = 0; i < city.triangles.size(); ++i) {
        if (city.material_ids[i] != 1) continue;
        const auto& p = city.triangles[i].v0;
        const auto distance = p[0]*p[0] + p[2]*p[2];
        if (distance < nearest) {
            nearest = distance;
            ground = p[1];
        }
    }
    StreetActivity activity(city);
    activity.write_sound_paths(sound_paths, ground);
    pictor::GlfwSurfaceProvider surface;
    if (!surface.create({320, 180, "Sonus Shibuya reel", false, false})) {
        throw std::runtime_error("Cannot create Vulkan surface");
    }
    pictor::VulkanContext vk;
    if (!vk.initialize(&surface)) throw std::runtime_error("Pictor could not initialize Vulkan");
    pictor::SharcGpuExecutor sharc;
    pictor::SharcConfig config;
    config.max_rays = width * height;
    config.max_ray_steps = 32;
    if (!sharc.initialize(vk, REEL_SHADERS, config) || !sharc.upload_scene(city.upload())) {
        throw std::runtime_error("Pictor could not initialize the SHaRC scene");
    }
    sharc.set_scene_far(360.f);
    Readback readback{vk.device()};
    readback.initialize(vk.physical_device(), sharc.output_size());
    std::vector<uint8_t> rgb(static_cast<size_t>(width) * height * 3);
    std::ofstream stream(output, std::ios::binary);
    if (!stream) throw std::runtime_error("Cannot open RGB output");
    constexpr int cache_warmup = 6;
    for (int frame = -cache_warmup; frame < static_cast<int>(range.count); ++frame) {
        surface.poll_events();
        if (surface.should_close()) throw std::runtime_error("Capture cancelled");
        const double second = static_cast<double>(range.first + std::max(0, frame)) / range.fps;
        const auto scene = cue_at(second);
        const auto daylight = transition(second, scene, &Cue::daylight);
        const auto rain = transition(second, scene, &Cue::rain);
        const auto p = camera_position(second);
        const Vec eye{p[0], p[1]+ground, p[2]};
        const auto fwd = unit({-.9f, -.04f - .08f*(1-daylight), -.7f});
        const auto right = unit({-fwd.z, 0, fwd.x});
        const Vec up{right.y*fwd.z-right.z*fwd.y, right.z*fwd.x-right.x*fwd.z,
                     right.x*fwd.y-right.y*fwd.x};
        sharc.begin_frame(eye);
        sharc.set_camera(fwd, right, up, .62f, static_cast<float>(width)/height, width);
        auto* lights = sharc.lights_mapped();
        lights[0] = {{.55f, .13f + .7f * daylight, -.3f, -1.f},
                     {.55f + .45f * daylight, .62f + .28f * daylight,
                      .86f - .23f * daylight, .33f + 2.7f * daylight}};
        lights[1] = {{0, 1, 0, -1}, {.39f, .54f, .88f, daylight * .42f + .22f}};
        lights[2] = {{-20, ground+5, -15, 24}, {.89f, .11f, .48f, 4.f * (1-daylight)}};
        lights[3] = {{-50, ground+6, -29, 24}, {.04f, .59f, .9f, 4.f * (1-daylight)}};
        lights[4] = {{-10, ground+4, -12, 30}, {.21f, .54f, .9f, 4.f * (1-daylight)}};
        lights[5] = {{2, ground+4, 1, 32}, {.91f, .14f, .46f, 3.f * (1-daylight)}};
        sharc.set_counts(config.max_rays, 6);
        read_frame(vk, sharc, readback, activity, city, second, rain, daylight);
        if (frame < 0) continue;
        const auto* hdr = static_cast<const float*>(readback.data);
        for (uint32_t pixel = 0; pixel < config.max_rays; ++pixel) {
            const auto streak = rain * (((pixel + frame*359u) * 0x9e3779b9u) % 1733 == 0 ? .23f : 0.f);
            const bool sky = hdr[pixel*4] == 0 && hdr[pixel*4+1] == 0 && hdr[pixel*4+2] == 0;
            const float horizon = static_cast<float>(pixel / width) / height;
            const float sky_color[]{.22f + .13f*horizon, .37f, .65f - .24f*horizon};
            for (unsigned channel = 0; channel < 3; ++channel) {
                const auto value = sky ? sky_color[channel] * (.018f+.98f*daylight) :
                    hdr[pixel*4+channel] * (1.f+.8f*(1-daylight)) + .008f;
                rgb[pixel*3+channel] = srgb(value * (1-.2f*rain) + streak);
            }
        }
        stream.write(reinterpret_cast<const char*>(rgb.data()), rgb.size());
        if (!stream) throw std::runtime_error("RGB write failed");
    }
    stream.close();
    if (!stream) throw std::runtime_error("RGB close failed");
    if (!sharc.frame_index()) throw std::runtime_error("SHaRC did not render any frames");
    std::cout << "SHaRC rendered " << range.count << " frames\n";
}
}
