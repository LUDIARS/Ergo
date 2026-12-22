// live_review_demo: the window. GLFW + Vulkan through ergo_render's FrameComposer with two passes: the game
// (SceneLayer) and the live review (ReviewOverlay). The capture reads the frame between them (§5.2), input goes
// through attach_glfw first (EG-LR-4), and the HUD can be moved with the layout tool and submitted (§17).
#include <chrono>
#include <cstdio>
#include <memory>
#include <string>

#include "demo_host.h"
#include "demo_modes.h"
#include "ergo/common/env_var.h"
#include "ergo/live_review/glfw_attach.h"
#include "ergo/live_review/overlay.h"
#include "ergo/live_review/overlay_capture.h"
#include "ergo/render/frame_composer.h"
#include "ergo/render/render_context.h"
#include "pictor/surface/glfw_surface_provider.h"
#include "pictor/surface/vulkan_context.h"
#include "scene_layer.h"

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#if defined(LR_DEMO_HAS_HTTP)
#include "ergo/live_review/http_transport.h"
#endif

#ifndef LR_DEMO_SHADER_DIR
#define LR_DEMO_SHADER_DIR ""
#endif

namespace lr_demo {

namespace {

namespace lr = ergo::live_review;

int fail(const std::string& why, int code) {
    std::fprintf(stderr, "live_review_demo: %s\n", why.c_str());
    return code;
}

/// Logical viewport = the design 1280×720; the framebuffer may be larger (display scale).
float framebuffer_scale(GLFWwindow* window) {
    int fw = 0, fh = 0;
    glfwGetFramebufferSize(window, &fw, &fh);
    return fw > 0 ? static_cast<float>(fw) / static_cast<float>(kViewportWidth) : 1.0f;
}

float window_to_viewport(GLFWwindow* window) {
    int ww = 0, wh = 0;
    glfwGetWindowSize(window, &ww, &wh);
    return ww > 0 ? static_cast<float>(kViewportWidth) / static_cast<float>(ww) : 1.0f;
}

} // namespace

int run_window() {
    DemoSettings settings = read_settings([](const char* name) { return ergo::common::env_var(name); });
    settings.config.shader_dir = LR_DEMO_SHADER_DIR;
    for (const auto& note : settings.notes) std::fprintf(stderr, "live_review_demo: %s\n", note.c_str());

    pictor::GlfwSurfaceProvider surface;
    pictor::GlfwWindowConfig    wc;
    wc.width     = kViewportWidth;
    wc.height    = kViewportHeight;
    wc.title     = "Ergo live review demo";
    wc.resizable = false;  // the demo keeps the 16:9 design viewport (Praeforma compares the aspect ratio)
    if (!surface.create(wc)) return fail("the window could not be created (GLFW)", 3);

    pictor::VulkanContext       vk;
    pictor::VulkanContextConfig vc;
    vc.enable_swapchain_transfer_src = true;  // the capture reads the swapchain
    bool can_capture                 = vk.initialize(&surface, vc);
    if (!can_capture) {
        std::fprintf(stderr, "live_review_demo: no transfer reads on this swapchain: shots go without images\n");
        vk.shutdown();
        if (!vk.initialize(&surface)) return fail("Vulkan could not start: " + vk.init_result().detail, 4);
    }

    int code = 0;
    {
        DemoPasses passes = create_demo_passes(vk.device(), vk.swapchain_format());
        ergo::render::RenderContext rc;
        rc.vk         = &vk;
        rc.surface    = &surface;
        rc.shader_dir = settings.config.shader_dir;

        lr::CaptureOptions capture_options;
        capture_options.swapchain_transfer_src = can_capture;
        lr::OverlayCapture capture(rc, capture_options);

        lr::SessionDeps deps;
        deps.capture = &capture;
#if defined(LR_DEMO_HAS_HTTP)
        auto transport = lr::make_http_transport();
        deps.transport = transport.get();
#else
        std::fprintf(stderr, "live_review_demo: built without ergo_live_review_http: submissions stay in the outbox\n");
#endif
        DemoHost host;
        if (passes.scene == VK_NULL_HANDLE || !host.start(settings, deps, /*devices=*/true)) {
            code = fail("the demo could not start (render passes / HUD)", 5);
        }
        SceneLayer                 scene(host.hud, settings.config.shader_dir);
        std::unique_ptr<lr::ReviewOverlay> overlay;
        ergo::render::FrameComposer composer;
        if (code == 0) {
            overlay = std::make_unique<lr::ReviewOverlay>(*host.ui);
            VkClearValue clear{};
            clear.color = {{0.12f, 0.13f, 0.16f, 1.0f}};
            composer.add_pass(passes.scene, {&scene}, {clear});
            composer.add_pass(passes.overlay, {overlay.get()}, {});
            capture.install(composer, 1);
            const auto init = composer.initialize(rc);
            if (init != ergo::render::RenderBackendError::None) {
                code = fail(std::string("render setup failed: ") + ergo::render::to_string(init), 6);
            } else if (!scene.error().empty()) {
                code = fail(scene.error(), 7);
            } else if (!overlay->ready()) {
                std::fprintf(stderr, "live_review_demo: %s\n", overlay->error().c_str());  // the game goes on
            }
        }
        if (code == 0) {
            const float scale = framebuffer_scale(surface.glfw_window());
            host.ui->set_viewport(lr::Viewport{kViewportWidth, kViewportHeight, scale});
            auto input = lr::attach_glfw(surface.glfw_window(), *host.ui);
            if (input) input->set_pointer_transform(window_to_viewport(surface.glfw_window()));
            auto last = std::chrono::steady_clock::now();
            while (!surface.should_close()) {
                glfwPollEvents();
                const auto  now = std::chrono::steady_clock::now();
                const float dt  = std::chrono::duration<float>(now - last).count();
                last            = now;
                const float world_dt = host.frame(dt);
                scene.set_frame(host.player.rect(), scale);
                ergo::render::FrameContext frame;
                frame.dt     = world_dt;  // the live review itself runs on real time (ReviewUi::tick)
                frame.extent = vk.swapchain_extent();
                if (!composer.run_frame(frame)) {
                    code = fail(std::string("frame failed: ") + ergo::render::to_string(composer.last_error()), 8);
                    break;
                }
            }
        }
        vk.device_wait_idle();
        capture.shutdown();
        composer.shutdown();
        destroy_demo_passes(vk.device(), passes);
    }
    vk.shutdown();
    surface.destroy();
    return code;
}

} // namespace lr_demo
