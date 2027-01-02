// figure_stage — .ergofig を、 Ergo のゲームループ (FrameComposer) の画面に出す見本。
//
//   ergo_example_figure_stage --figure <ファイルかフォルダ> [--prefix hero]
//   ergo_example_figure_stage --figure hero.ergofig --shot out.png --yaw 30
//
// 動いている間にファイルを書き出し直すと、 止めずに見た目が入れ替わる。
// 左ドラッグ = 回す、 ホイール = 寄る、 左右キー = 動きを替える、 C = 書き出した時のカメラ、 S = 舞台の箱。

#include "frame_png.h"

#include "ergo/figure/figure_layer.h"
#include "ergo/io/file.h"
#include "ergo/render/frame_composer.h"
#include "ergo/render/render_context.h"
#include "ergo/render/stage_renderer.h"
#include "pictor/surface/glfw_surface_provider.h"
#include "pictor/surface/vulkan_context.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace {

using ergo::figure::FigureLayer;
using ergo::figure::Mat4;

struct Options {
    std::string figure, prefix, clip, shot, cache = "figure_cache", shaders = "shaders";
    float       yaw = 0, pitch = 0, span = 1.68f, at_y = 0.79f, time = 0;
    std::uint32_t width = 720, height = 1080, background = 0xE8EEF1;
    bool        figure_camera = false, stage = false, perspective = false, ground = true;
    int         bench = 0;
    std::vector<std::pair<std::string, float>> controls;
};

bool parse(int argc, char** argv, Options& o) {
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        const auto next = [&]() -> const char* { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--figure") o.figure = next();
        else if (a == "--prefix") o.prefix = next();
        else if (a == "--clip") o.clip = next();
        else if (a == "--time") o.time = std::strtof(next(), nullptr);
        else if (a == "--shot") o.shot = next();
        else if (a == "--cache") o.cache = next();
        else if (a == "--shaders") o.shaders = next();
        else if (a == "--yaw") o.yaw = std::strtof(next(), nullptr);
        else if (a == "--pitch") o.pitch = std::strtof(next(), nullptr);
        else if (a == "--span") o.span = std::strtof(next(), nullptr);
        else if (a == "--at-y") o.at_y = std::strtof(next(), nullptr);
        else if (a == "--size") { if (std::sscanf(next(), "%ux%u", &o.width, &o.height) != 2) return false; }
        else if (a == "--background") o.background = static_cast<std::uint32_t>(std::strtoul(next(), nullptr, 16));
        else if (a == "--figure-camera") o.figure_camera = true;
        else if (a == "--perspective") o.perspective = true;
        else if (a == "--stage") o.stage = true;
        else if (a == "--no-ground") o.ground = false;
        else if (a == "--set") {
            const std::string v = next();
            const std::size_t k = v.find('=');
            if (k == std::string::npos) return false;
            o.controls.emplace_back(v.substr(0, k), std::strtof(v.c_str() + k + 1, nullptr));
        }
        else if (a == "--bench") o.bench = std::atoi(next());
        else return false;
    }
    return !o.figure.empty() && o.width >= 16 && o.height >= 16 && o.width <= 8192 && o.height <= 8192 && o.span > 0;
}

/// 奥行き付きの pass。 swapchain の画像ごとに描き先を持つ。
struct StagePass {
    VkDevice                   device = VK_NULL_HANDLE;
    VkRenderPass               pass   = VK_NULL_HANDLE;
    VkImage                    depth  = VK_NULL_HANDLE;
    VkDeviceMemory             memory = VK_NULL_HANDLE;
    VkImageView                view   = VK_NULL_HANDLE;
    std::vector<VkFramebuffer> buffers;

    bool create(pictor::VulkanContext& vk) {
        device = vk.device();
        const VkExtent2D e = vk.swapchain_extent();
        VkAttachmentDescription at[2]{};
        at[0].format = vk.swapchain_format();
        at[1].format = VK_FORMAT_D32_SFLOAT;
        for (auto& a : at) {
            a.samples = VK_SAMPLE_COUNT_1_BIT;
            a.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
            a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        }
        at[0].finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        at[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
        const VkAttachmentReference color{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, z{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments = &color;
        sub.pDepthStencilAttachment = &z;
        VkSubpassDependency dep{};
        dep.srcSubpass = VK_SUBPASS_EXTERNAL;
        dep.srcStageMask = dep.dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
        dep.srcAccessMask = VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
        VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
        rp.attachmentCount = 2;
        rp.pAttachments = at;
        rp.subpassCount = rp.dependencyCount = 1;
        rp.pSubpasses = &sub;
        rp.pDependencies = &dep;
        VkImageCreateInfo im{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        im.imageType = VK_IMAGE_TYPE_2D;
        im.format = VK_FORMAT_D32_SFLOAT;
        im.extent = {e.width, e.height, 1};
        im.mipLevels = im.arrayLayers = 1;
        im.samples = VK_SAMPLE_COUNT_1_BIT;
        im.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
        if (vkCreateRenderPass(device, &rp, nullptr, &pass) != VK_SUCCESS || vkCreateImage(device, &im, nullptr, &depth) != VK_SUCCESS) return false;
        VkMemoryRequirements need;
        vkGetImageMemoryRequirements(device, depth, &need);
        if (!allocate(vk.physical_device(), need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, memory) || vkBindImageMemory(device, depth, memory, 0) != VK_SUCCESS) return false;
        VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        vi.image = depth;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = VK_FORMAT_D32_SFLOAT;
        vi.subresourceRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
        if (vkCreateImageView(device, &vi, nullptr, &view) != VK_SUCCESS) return false;
        for (const VkImageView color_view : vk.swapchain_image_views()) {
            const VkImageView views[] = {color_view, view};
            VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
            fb.renderPass = pass;
            fb.attachmentCount = 2;
            fb.pAttachments = views;
            fb.width = e.width;
            fb.height = e.height;
            fb.layers = 1;
            buffers.push_back(VK_NULL_HANDLE);
            if (vkCreateFramebuffer(device, &fb, nullptr, &buffers.back()) != VK_SUCCESS) return false;
        }
        return true;
    }
    bool allocate(VkPhysicalDevice physical, const VkMemoryRequirements& need, VkMemoryPropertyFlags flags, VkDeviceMemory& out) const {
        VkPhysicalDeviceMemoryProperties p;
        vkGetPhysicalDeviceMemoryProperties(physical, &p);
        for (std::uint32_t i = 0; i < p.memoryTypeCount; ++i)
            if ((need.memoryTypeBits >> i & 1) && (p.memoryTypes[i].propertyFlags & flags) == flags) {
                VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
                a.allocationSize = need.size;
                a.memoryTypeIndex = i;
                return vkAllocateMemory(device, &a, nullptr, &out) == VK_SUCCESS;
            }
        return false;
    }
    void destroy() {
        if (!device) return;
        vkDeviceWaitIdle(device);
        for (VkFramebuffer b : buffers) if (b) vkDestroyFramebuffer(device, b, nullptr);
        if (view) vkDestroyImageView(device, view, nullptr);
        if (depth) vkDestroyImage(device, depth, nullptr);
        if (memory) vkFreeMemory(device, memory, nullptr);
        if (pass) vkDestroyRenderPass(device, pass, nullptr);
        *this = {};
    }
    static VkFramebuffer pick(std::uint32_t index, void* self) {
        const auto& b = static_cast<StagePass*>(self)->buffers;
        return index < b.size() ? b[index] : VK_NULL_HANDLE;
    }
};

/// 画面に出した絵を読み戻して PNG にする。
bool save_screen(pictor::VulkanContext& vk, StagePass& pass, std::uint32_t index, const std::string& path) {
    const VkDevice   d = vk.device();
    const VkExtent2D e = vk.swapchain_extent();
    VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size  = VkDeviceSize(e.width) * e.height * 4;
    bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VkBuffer       buffer = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    void*          data   = nullptr;
    vkDeviceWaitIdle(d);
    bool ok = vkCreateBuffer(d, &bi, nullptr, &buffer) == VK_SUCCESS;
    VkMemoryRequirements need{};
    if (ok) vkGetBufferMemoryRequirements(d, buffer, &need);
    ok = ok && pass.allocate(vk.physical_device(), need, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, memory) &&
         vkBindBufferMemory(d, buffer, memory, 0) == VK_SUCCESS && vkMapMemory(d, memory, 0, VK_WHOLE_SIZE, 0, &data) == VK_SUCCESS;
    if (ok) {
        VkCommandBuffer cmd = vk.begin_single_time_commands();
        const auto move = [&](VkImageLayout from, VkImageLayout to) {
            VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
            b.srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT;
            b.dstAccessMask = VK_ACCESS_MEMORY_READ_BIT;
            b.oldLayout = from;
            b.newLayout = to;
            b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
            b.image = vk.swapchain_images()[index];
            b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, 1, &b);
        };
        move(VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {e.width, e.height, 1};
        vkCmdCopyImageToBuffer(cmd, vk.swapchain_images()[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &c);
        move(VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
        vk.end_single_time_commands(cmd);
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(bi.size));
        std::memcpy(rgba.data(), data, rgba.size());
        const VkFormat f = vk.swapchain_format();
        if (f == VK_FORMAT_B8G8R8A8_SRGB || f == VK_FORMAT_B8G8R8A8_UNORM)
            for (std::size_t i = 0; i < rgba.size(); i += 4) std::swap(rgba[i], rgba[i + 2]);
        ok = ergo::io::write_file(path, figure_stage::encode_png(rgba, e.width, e.height));
    }
    if (buffer) vkDestroyBuffer(d, buffer, nullptr);
    if (memory) vkFreeMemory(d, memory, nullptr);
    return ok;
}

/// 足元の床と、 前後が分かる箱。
void add_boxes(ergo::render::StageRenderer& stage) {
    std::vector<ergo::render::StageVertex> v;
    std::vector<std::uint32_t>             ix;
    for (int axis = 0; axis < 3; ++axis)
        for (int side = -1; side <= 1; side += 2) {
            const auto base = static_cast<std::uint32_t>(v.size());
            for (int k = 0; k < 4; ++k) {
                ergo::render::StageVertex q{};
                const float a = (k == 1 || k == 2) ? 0.5f : -0.5f, b = k >= 2 ? 0.5f : -0.5f;
                q.pos[axis] = side * 0.5f;
                q.pos[(axis + 1) % 3] = a * side;
                q.pos[(axis + 2) % 3] = b;
                q.normal[axis] = static_cast<float>(side);
                v.push_back(q);
            }
            for (const std::uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) ix.push_back(base + k);
        }
    const ergo::render::StageMesh* cube = stage.upload_mesh(v, ix);
    const auto box = [&](float x, float y, float z, float sx, float sy, float sz, float r, float g, float b) {
        ergo::render::StageDrawable d;
        d.mesh = cube;
        const float color[4] = {r, g, b, 1}, m[16] = {sx, 0, 0, 0, 0, sy, 0, 0, 0, 0, sz, 0, x, y, z, 1};
        std::memcpy(d.color, color, sizeof(color));
        std::memcpy(d.model, m, sizeof(m));
        return d;
    };
    stage.set_drawables({box(0, -0.05f, 0, 4, 0.1f, 4, 0.55f, 0.60f, 0.62f), box(-0.30f, 0.15f, 0.42f, 0.4f, 0.3f, 0.3f, 0.80f, 0.55f, 0.35f),
                         box(0.6f, 0.45f, -0.6f, 0.5f, 0.9f, 0.5f, 0.35f, 0.50f, 0.70f)});
}

/// 自分のカメラ。 平行か、 望遠ぎみの遠近。
void orbit(const Options& o, float aspect, ergo::render::FrameContext& f) {
    constexpr float rad = 3.14159265f / 180;
    const float y = o.yaw * rad, p = o.pitch * rad, fov = 24, half = o.span / 2;
    const float distance = o.perspective ? half / std::tan(fov / 2 * rad) : 6;
    const ergo::render::Vec3 at{0, o.at_y, 0};
    const ergo::render::Vec3 eye{std::sin(y) * std::cos(p) * distance, at.y + std::sin(p) * distance, std::cos(y) * std::cos(p) * distance};
    ergo::render::look_at_rh(eye, at, {0, 1, 0}, f.view);
    if (o.perspective) { ergo::render::perspective_vk(fov, aspect, 0.1f, distance + 20, f.proj); return; }
    const float n = 0.1f, z = 20, m[16] = {1 / (half * aspect), 0, 0, 0, 0, -1 / half, 0, 0, 0, 0, 1 / (n - z), 0, 0, 0, n / (n - z), 1};
    std::memcpy(f.proj, m, sizeof(m));
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    if (!parse(argc, argv, o)) {
        std::fprintf(stderr, "usage: %s --figure <file.ergofig | folder> [--prefix name] [--clip name] [--time s] [--size 720x1080]\n"
                             "  [--yaw deg] [--pitch deg] [--span m] [--at-y m] [--perspective] [--figure-camera] [--stage] [--no-ground]\n"
                             "  [--background RRGGBB] [--cache dir] [--shaders dir] [--shot out.png] [--bench frames] [--set name=weight ...]\n", argv[0]);
        return 2;
    }
    pictor::GlfwSurfaceProvider surface;
    pictor::GlfwWindowConfig    wc;
    wc.width = o.width;
    wc.height = o.height;
    wc.title = "figure_stage";
    wc.resizable = false;
    wc.vsync = o.shot.empty() && !o.bench;
    if (!surface.create(wc)) { std::fprintf(stderr, "窓を開けない\n"); return 3; }
    pictor::VulkanContext       vk;
    pictor::VulkanContextConfig vc;
    vc.app_name = "figure_stage";
    vc.create_default_render_pass = false;
    vc.enable_swapchain_transfer_src = !o.shot.empty();
    if (!vk.initialize(&surface, vc)) { std::fprintf(stderr, "Vulkan を始められない: %s\n", vk.init_result().detail.c_str()); return 4; }

    int code = 0;
    {
        StagePass pass;
        if (!pass.create(vk)) { std::fprintf(stderr, "描き先を作れない\n"); pass.destroy(); vk.shutdown(); return 5; }
        ergo::figure::FigureLayerConfig config;
        config.shader_cache = o.cache;
        config.host_depth   = true;
        FigureLayer figure(config);
        figure.on_message = [](const std::string& m, bool error) { std::fprintf(error ? stderr : stdout, "%s\n", m.c_str()); std::fflush(stdout); };
        ergo::render::StageRenderer stage;
        ergo::render::RenderContext rc;
        rc.vk = &vk;
        rc.surface = &surface;
        rc.shader_dir = o.shaders;

        const auto part = [&](int shift) { const float s = (o.background >> shift & 255) / 255.0f; return s <= 0.04045f ? s / 12.92f : std::pow((s + 0.055f) / 1.055f, 2.4f); };
        VkClearValue clears[2]{};
        clears[0].color = {{part(16), part(8), part(0), 1}};
        clears[1].depthStencil = {1, 0};
        ergo::render::FrameComposer composer;
        std::vector<ergo::render::IRenderLayer*> layers;
        if (o.stage) {
            stage.set_render_pass(pass.pass);  // StageRenderer は initialize の中で描き方を作る
            layers.push_back(&stage);
        }
        layers.push_back(&figure);
        composer.add_pass(pass.pass, layers, {clears[0], clears[1]});
        composer.set_framebuffer_provider(0, &StagePass::pick, &pass);
        composer.set_pre_pass_hook(0, &FigureLayer::prepare_hook, &figure);
        if (!o.stage) {  // 背景を体と一緒に塗ると、 ふちの混ざり方まで書き出し元と同じになる
            for (int i = 0; i < 3; ++i) figure.options().clear[i] = (o.background >> (16 - i * 8) & 255) / 255.0f;
            figure.options().clear[3] = 1;
        }
        figure.options().ground = o.ground;
        if (composer.initialize(rc) != ergo::render::RenderBackendError::None) code = 6;
        if (o.stage) add_boxes(stage);

        const bool once = !o.shot.empty() || o.bench > 0;
        figure.play(o.clip);
        figure.seek(o.time);
        for (const auto& [name, weight] : o.controls) figure.set_control(name, weight);
        if (once) { if (!code && !figure.load_now(o.figure)) code = 7; }
        else figure.watch(o.figure, o.prefix);

        GLFWwindow* win = surface.glfw_window();
        static float wheel = 0;
        glfwSetScrollCallback(win, [](GLFWwindow*, double, double y) { wheel += static_cast<float>(y); });
        double mx = 0, my = 0;
        bool   keys[4] = {};
        int    clip = -1, frames = 0;
        const auto begin = std::chrono::steady_clock::now();
        auto       last  = begin;
        while (!code && !surface.should_close()) {
            surface.poll_events();
            const auto now = std::chrono::steady_clock::now();
            const float dt = once ? 0.0f : std::min(0.1f, std::chrono::duration<float>(now - last).count());
            last = now;
            double x, y;
            glfwGetCursorPos(win, &x, &y);
            if (glfwGetMouseButton(win, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) {
                o.yaw -= static_cast<float>(x - mx) * 0.4f;
                o.pitch = std::clamp(o.pitch + static_cast<float>(y - my) * 0.3f, -60.0f, 85.0f);
                o.figure_camera = false;
            }
            mx = x; my = y;
            o.span = std::clamp(o.span * std::pow(0.9f, wheel), 0.1f, 8.0f);
            wheel = 0;
            const auto hit = [&](int slot, int key) { const bool d = glfwGetKey(win, key) == GLFW_PRESS, r = d && !keys[slot]; keys[slot] = d; return r; };
            const int step = (hit(0, GLFW_KEY_RIGHT) ? 1 : 0) - (hit(1, GLFW_KEY_LEFT) ? 1 : 0);
            if (const auto* f = figure.figure(); f && step) {
                const int n = static_cast<int>(f->clips.size()) + 1;
                clip = (clip + 1 + step + n) % n - 1;
                figure.play(clip < 0 ? "" : f->clips[clip].name);
                std::printf("動き: %s\n", clip < 0 ? "(書き出した時の姿勢)" : f->clips[clip].name.c_str());
            }
            if (hit(2, GLFW_KEY_C)) o.figure_camera = !o.figure_camera;

            ergo::render::FrameContext frame;
            frame.dt = dt;
            frame.extent = vk.swapchain_extent();
            frame.frame_index = composer.frame_count();
            const float aspect = static_cast<float>(frame.extent.width) / static_cast<float>(frame.extent.height);
            orbit(o, aspect, frame);
            Mat4 view, projection;
            if (o.figure_camera && figure.figure() && ergo::figure::figure_camera(*figure.figure(), aspect, view, projection)) {
                std::memcpy(frame.view, view.data(), sizeof(frame.view));
                std::memcpy(frame.proj, projection.data(), sizeof(frame.proj));
            }
            if (!composer.run_frame(frame)) { code = 8; break; }
            ++frames;
            if (!o.shot.empty() && !o.bench) {
                if (!save_screen(vk, pass, composer.last_presented_index(), o.shot)) code = 9;
                break;
            }
            if (o.bench && frames >= o.bench) {
                vkDeviceWaitIdle(vk.device());
                const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
                const auto   t = figure.renderer().stats();
                std::printf("%d 枚 %.3f 秒 = 1枚 %.2f ms (描く物 %u、 描き方 %u、 三角形 %u)\n", frames, s, s * 1000 / frames, t.draws, t.pipelines, t.triangles);
                break;
            }
        }
        composer.shutdown();
        pass.destroy();
    }
    vk.shutdown();
    return code;
}
