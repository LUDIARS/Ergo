#include "sharc_capture.h"
#include "camera_route.h"
#include "city_mesh.h"
#include "street_activity.h"
#include <pictor/gi/sharc_executor.h>
#include <pictor/surface/glfw_surface_provider.h>
#include <pictor/surface/vulkan_context.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <vector>
#if REEL_HAS_PICTOR_GBUFFER
#include "gbuffer_renderer.h"
#endif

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
    bool coherent = false;
    std::vector<float> cached_copy;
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
        int best = -1;
        uint32_t index = 0;
        for (uint32_t i = 0; i < types.memoryTypeCount; ++i) {
            const auto flags = types.memoryTypes[i].propertyFlags;
            if (!(required.memoryTypeBits & (1u << i)) || !(flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) continue;
            const int score = (flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT ? 2 : 0) +
                              (flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ? 1 : 0);
            if (score > best) { best = score; index = i; }
        }
        if (best < 0) throw std::runtime_error("No host-visible Vulkan readback memory");
        const auto flags = types.memoryTypes[index].propertyFlags;
        coherent = (flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0;
        if (!(flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) {
            cached_copy.resize(static_cast<size_t>(bytes / sizeof(float)));
        }
        VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        alloc.allocationSize = required.size;
        alloc.memoryTypeIndex = index;
        check(vkAllocateMemory(device, &alloc, nullptr, &memory), "Cannot allocate SHaRC readback");
        check(vkBindBufferMemory(device, buffer, memory, 0), "Cannot bind SHaRC readback");
        check(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, &data), "Cannot map SHaRC readback");
    }

    const float* pixels() {
        if (!coherent) {
            VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
            range.memory = memory;
            range.size = VK_WHOLE_SIZE;
            check(vkInvalidateMappedMemoryRanges(device, 1, &range), "Cannot invalidate SHaRC readback");
        }
        if (cached_copy.empty()) return static_cast<const float*>(data);
        // A sequential copy avoids per-channel reads from write-combined GPU memory.
        std::memcpy(cached_copy.data(), data, cached_copy.size() * sizeof(float));
        return cached_copy.data();
    }
};

using Vec = pictor::float3;
Vec unit(Vec value) {
    const auto length = std::sqrt(value.x*value.x + value.y*value.y + value.z*value.z);
    return {value.x/length, value.y/length, value.z/length};
}

#if REEL_HAS_PICTOR_GBUFFER
using Matrix = std::array<float, 16>;

Vec cross(Vec a, Vec b) {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}

float dot(Vec a, Vec b) {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}

Matrix projection(Vec eye, Vec forward, Vec right, Vec up, float fov, float aspect) {
    const auto x = 1.f / (fov*aspect), y = 1.f / fov;
    constexpr float near_plane = .05f, far_plane = 360.f;
    constexpr float depth = far_plane/(far_plane-near_plane);
    return {x*right.x, -y*up.x, depth*forward.x, forward.x,
            x*right.y, -y*up.y, depth*forward.y, forward.y,
            x*right.z, -y*up.z, depth*forward.z, forward.z,
            -x*dot(eye,right), y*dot(eye,up), -depth*(dot(eye,forward)+near_plane), -dot(eye,forward)};
}

Matrix sunlight_projection(Vec sun, float ground) {
    const auto f = unit({-sun.x,-sun.y,-sun.z});
    const auto r = unit(cross(f,{0,1,0}));
    const auto u = cross(r,f);
    constexpr float span = 104.f, depth = span*4.f;
    const Vec eye{-24.f-f.x*span*2.f, ground+9.f-f.y*span*2.f, -12.f-f.z*span*2.f};
    return {r.x/span,u.x/span,f.x/depth,0, r.y/span,u.y/span,f.y/depth,0,
            r.z/span,u.z/span,f.z/depth,0, -dot(eye,r)/span,-dot(eye,u)/span,-dot(eye,f)/depth,1};
}

struct RasterFrame {
    sharc_demo::GBufferRenderer renderer;
    Matrix camera{}, sun{};
    Vec eye{};
    void record(VkCommandBuffer cmd) {
        const float position[]{eye.x, eye.y, eye.z};
        renderer.record(cmd, camera.data(), sun.data(), position);
    }
};
#else
struct RasterFrame { void record(VkCommandBuffer) {} };
#endif
uint8_t display_value(float value) {
    constexpr unsigned last = 32768;
    constexpr float scale = 2048.f;
    static const auto curve = [] {
        std::array<uint8_t, last + 1> lut{};
        for (unsigned i = 0; i <= last; ++i) {
            const auto x = i / scale;
            const auto filmic = std::min(1.f, (x*(2.51f*x+.03f))/(x*(2.43f*x+.59f)+.14f));
            lut[i] = static_cast<uint8_t>(255.f * std::pow(filmic, 1.f/2.2f) + .5f);
        }
        return lut;
    }();
    if (!std::isfinite(value) || value <= 0) return 0;
    return curve[static_cast<unsigned>(std::min(static_cast<float>(last), value*scale))];
}

template<class Element>
void upload_changed(VkCommandBuffer cmd, VkBuffer buffer, const std::vector<Element>& values, size_t first) {
    constexpr auto chunk = 65536 / sizeof(Element);
    static_assert(sizeof(Element) % 4 == 0);
    for (auto i = first; i < values.size(); i += chunk) {
        const auto count = std::min(chunk, values.size() - i);
        vkCmdUpdateBuffer(cmd, buffer, VkDeviceSize(i) * sizeof(Element),
                          count * sizeof(Element), values.data() + i);
    }
}

void read_frame(pictor::VulkanContext& vk, pictor::SharcGpuExecutor& sharc, const Readback& readback,
                StreetActivity& activity, CityMesh& city, RasterFrame& raster,
                double second, float rain, float daylight) {
    activity.update(second, rain, city);
    activity.update_materials(second, daylight, rain, city);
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
    upload_changed(cmd, sharc.scene_tris_buffer(), city.triangles, activity.first_triangle());
    upload_changed(cmd, sharc.scene_materials_buffer(), city.materials, 0);
    ready.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    ready.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
                         VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                         0, 1, &ready, 0, nullptr, 0, nullptr);
    raster.record(cmd);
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
        if (city.material_ids[i] != road_material) continue;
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
    config.table_size = 1u << 13;
    config.max_rays = width * height;
    config.base_cell_size = .65f;
    config.max_ray_steps = 10;
    if (!sharc.initialize(vk, REEL_SHADERS, config) || !sharc.upload_scene(city.upload())) {
        throw std::runtime_error("Pictor could not initialize the SHaRC scene");
    }
    sharc.set_scene_far(360.f);
    RasterFrame raster;
#if REEL_HAS_PICTOR_GBUFFER
    if (!raster.renderer.initialize(vk, REEL_SHADERS, width, height, city.upload().tri_count,
            sharc.scene_tris_buffer(), sharc.scene_tris_size(),
            sharc.scene_tri_mats_buffer(), sharc.scene_tri_mats_size(),
            sharc.tri_ao_buffer(), sharc.tri_ao_size(),
            sharc.scene_materials_buffer(), sharc.scene_materials_size(),
            sharc.atlas_view(), sharc.atlas_sampler())) {
        throw std::runtime_error("Cannot initialize Pictor raster visibility");
    }
    sharc.set_gbuffer(raster.renderer.albedo_ao_view(), raster.renderer.normal_rough_view(),
                      raster.renderer.dist_mfp_view(), raster.renderer.sun_shadow_view());
    sharc.set_hybrid(true);
#endif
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
        constexpr float fov = .62f;
        const auto aspect = static_cast<float>(width)/height;
        sharc.set_camera(fwd, right, up, fov, aspect, width);
        auto* lights = sharc.lights_mapped();
        const auto dusk = std::max(0.f, 1.f-std::abs(daylight-.55f)*3.2f);
        const auto night = 1.f-daylight;
        const Vec sun{.52f, .22f + .56f * daylight, -.38f};
        lights[0] = {{sun.x, sun.y, sun.z, -1.f},
                     {.63f + .37f * daylight + .24f*dusk, .69f + .22f*daylight,
                      .89f - .27f*daylight - .27f*dusk, .57f + 2.5f*daylight}};
        lights[1] = {{0, 1, .1f, -1}, {.47f, .61f, .88f, .41f + daylight * .36f}};
        for (unsigned i = 0; i < 6; ++i) {
            const auto x = 17.f-static_cast<float>(i)*14.f;
            const auto z = 12.f-static_cast<float>(i)*9.f;
            lights[2+i*2] = {{x-5.2f, ground+5, z+7.4f, 20}, {1.f, .68f, .32f, 9.0f*night}};
            lights[3+i*2] = {{x+5.2f, ground+4.8f, z-7.4f, 22}, {.22f, .61f, 1.f, 8.4f*night}};
        }
        sharc.set_counts(config.max_rays, 14);
#if REEL_HAS_PICTOR_GBUFFER
        raster.eye = eye;
        raster.camera = projection(eye, fwd, right, up, fov, aspect);
        raster.sun = sunlight_projection(sun, ground);
        sharc.set_sun_matrix(raster.sun.data());
#endif
        read_frame(vk, sharc, readback, activity, city, raster, second, rain, daylight);
        if (frame < 0) continue;
        const auto* hdr = readback.pixels();
        const auto clock = range.first + static_cast<uint32_t>(frame);
        const auto drop_offset = static_cast<uint32_t>(second * height * .78) % height;
        for (uint32_t pixel = 0; pixel < config.max_rays; ++pixel) {
            const auto y = pixel / width;
            float streak = 0.f;
            if (rain > .01f) {
                const auto drift = (y + height - drop_offset) % height;
                const auto column = (pixel % width + (y + clock)/5u) % width;
                const auto drop = (column * 0x9e3779b9u) ^ ((drift / 25u) * 0x85ebca6bu);
                if (drop % 203u < 3u && drift % 25u < 13u) {
                    streak = rain * .18f * (13u - drift % 25u) / 13.f;
                }
            }
            const bool sky = hdr[pixel*4] == 0 && hdr[pixel*4+1] == 0 && hdr[pixel*4+2] == 0;
            const float horizon = static_cast<float>(y) / height;
            const float sky_color[]{.22f + .13f*horizon, .37f, .65f - .24f*horizon};
            for (unsigned channel = 0; channel < 3; ++channel) {
                const auto value = sky ? sky_color[channel] * (.095f+.76f*daylight) :
                    hdr[pixel*4+channel] * (.83f+1.50f*night) + .018f + .014f*night;
                rgb[pixel*3+channel] = display_value(value * (1-.14f*rain) + streak);
            }
        }
        stream.write(reinterpret_cast<const char*>(rgb.data()), rgb.size());
        if (!stream) throw std::runtime_error("RGB write failed");
        if ((static_cast<uint32_t>(frame)+1) % (range.fps*4) == 0) {
            std::cout << "Capture " << frame+1 << '/' << range.count << '\n' << std::flush;
        }
    }
    stream.close();
    if (!stream) throw std::runtime_error("RGB close failed");
    if (!sharc.frame_index()) throw std::runtime_error("SHaRC did not render any frames");
    std::cout << "SHaRC rendered " << range.count << " frames\n";
}
}
