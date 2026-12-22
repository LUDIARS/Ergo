#pragma once
/// The GLFW input router behind attach_glfw (private to ergo_live_review_overlay and its tests).
/// GLFW is reached only through GlfwApi, so the routing can be checked without initialising GLFW.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

#ifndef GLFW_INCLUDE_NONE
#define GLFW_INCLUDE_NONE
#endif
#include <GLFW/glfw3.h>

#include "ergo/live_review/glfw_attach.h"
#include "ergo/live_review/ui_events.h"

namespace ergo::live_review::detail {

/// The GLFW functions the router calls (each returns the previous callback, as GLFW does).
struct GlfwApi {
    GLFWcursorposfun (*set_cursor_pos)(GLFWwindow*, GLFWcursorposfun)       = nullptr;
    GLFWmousebuttonfun (*set_mouse_button)(GLFWwindow*, GLFWmousebuttonfun) = nullptr;
    GLFWscrollfun (*set_scroll)(GLFWwindow*, GLFWscrollfun)                 = nullptr;
    GLFWkeyfun (*set_key)(GLFWwindow*, GLFWkeyfun)                           = nullptr;
    GLFWcharfun (*set_char)(GLFWwindow*, GLFWcharfun)                        = nullptr;
};

/// GLFW itself (glfw_attach.cpp).
const GlfwApi& real_glfw_api();

/// Where routed input goes first; true = used (not forwarded to the window's previous callback).
struct ReviewInput {
    std::function<bool(const PointerEvent&)> pointer;
    std::function<bool(const KeyEvent&)>     key;
    std::function<bool(std::string_view)>    text;
};

std::unique_ptr<GlfwAttachment> attach_glfw_with(GLFWwindow* window, ReviewInput input, const GlfwApi& api);

// ---- translation (GLFW values → ui_events) -------------------------------------------
Key           glfw_key(int key);
std::uint32_t glfw_mods(int mods);
PointerButton glfw_button(int button);
std::string   utf8_of(unsigned int codepoint);

} // namespace ergo::live_review::detail
