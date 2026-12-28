#pragma once
/// The Studio window: GLFW surface (Pictor GlfwSurfaceProvider), Pictor
/// VulkanContext, ergo_render FrameComposer with one UiLayer, driving a
/// ui::StudioApp. run() blocks until the window closes or `stop` is set.
#include "ergo/studio/host/plugin_host.h"
#include "ergo/studio/ui/studio_app.h"

#include <atomic>
#include <functional>
#include <string>

namespace ergo::studio::shell {

struct WindowConfig {
    std::string title = "Ergo Studio";
    int         width  = 1280;
    int         height = 800;
    std::string font_path;    ///< TTF / OTF / TTC
    std::string shader_dir;   ///< holds ui_widget.vert.spv / ui_widget.frag.spv
    ui::ViewLookup views;     ///< native tabs for plugins without their own view
    project::Launcher* launcher = nullptr;   ///< the window shows the launcher only (optional)
    project::IDevServerControl* devserver = nullptr;   ///< started / stopped from the launcher's rows (optional)
    /// Runs on the window's thread once per frame (dt in seconds): other
    /// screens that share the UI thread (the browser pages) are pumped here.
    std::function<void(float)> on_frame;
    bool capture_launcher = false;
};

/// Opens the window and runs the UI loop. Returns 0 on a normal close, or a
/// non-zero code with `err` set when the window / Vulkan / font cannot start.
int run_studio_window(host::PluginHost& host, const WindowConfig& cfg, const std::atomic<bool>& stop, std::string& err);

} // namespace ergo::studio::shell
