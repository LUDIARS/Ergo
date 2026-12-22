/// attach_glfw over GLFW itself and a ReviewUi.
#include "ergo/live_review/review_ui.h"
#include "glfw_router.h"

#include <string_view>
#include <utility>

namespace ergo::live_review {

namespace detail {

const GlfwApi& real_glfw_api() {
    static const GlfwApi api = [] {
        GlfwApi a;
        a.set_cursor_pos   = glfwSetCursorPosCallback;
        a.set_mouse_button = glfwSetMouseButtonCallback;
        a.set_scroll       = glfwSetScrollCallback;
        a.set_key          = glfwSetKeyCallback;
        a.set_char         = glfwSetCharCallback;
        return a;
    }();
    return api;
}

} // namespace detail

std::unique_ptr<GlfwAttachment> attach_glfw(GLFWwindow* window, ReviewUi& ui) {
    detail::ReviewInput input;
    input.pointer = [&ui](const PointerEvent& e) { return ui.on_pointer(e); };
    input.key     = [&ui](const KeyEvent& e) { return ui.on_key(e); };
    input.text    = [&ui](std::string_view text) { return ui.on_text(text); };
    return detail::attach_glfw_with(window, std::move(input), detail::real_glfw_api());
}

} // namespace ergo::live_review
