/// attach_glfw's routing: the live review first, the window's previous callback for what it did not use.
#include "glfw_router.h"

#include <map>
#include <utility>

namespace ergo::live_review {

struct GlfwAttachment::Impl {
    GLFWwindow*          window = nullptr;
    detail::GlfwApi      api;
    detail::ReviewInput  input;
    GLFWcursorposfun     prev_cursor = nullptr;
    GLFWmousebuttonfun   prev_button = nullptr;
    GLFWscrollfun        prev_scroll = nullptr;
    GLFWkeyfun           prev_key    = nullptr;
    GLFWcharfun          prev_char   = nullptr;
    float                scale       = 1.0f;
    float                offset_x    = 0.0f;
    float                offset_y    = 0.0f;
    float                x           = 0.0f;  ///< last pointer position, viewport px
    float                y           = 0.0f;
    std::uint32_t        mods        = 0;
    bool                 attached    = false;
};

namespace detail {

namespace {

using Impl = GlfwAttachment::Impl;

/// Attached windows (main thread only, like GLFW's callbacks).
std::map<GLFWwindow*, Impl*>& attachments() {
    static std::map<GLFWwindow*, Impl*> map;
    return map;
}

Impl* attachment_of(GLFWwindow* window) {
    const auto it = attachments().find(window);
    return it == attachments().end() ? nullptr : it->second;
}

bool offer_pointer(Impl& m, PointerPhase phase, PointerButton button, float wheel) {
    if (!m.input.pointer) return false;
    PointerEvent e;
    e.phase     = phase;
    e.button    = button;
    e.x         = m.x;
    e.y         = m.y;
    e.wheel_y   = wheel;
    e.modifiers = m.mods;
    return m.input.pointer(e);
}

void on_cursor(GLFWwindow* window, double x, double y) {
    Impl* m = attachment_of(window);
    if (!m) return;
    m->x = (static_cast<float>(x) - m->offset_x) * m->scale;
    m->y = (static_cast<float>(y) - m->offset_y) * m->scale;
    if (offer_pointer(*m, PointerPhase::Move, PointerButton::None, 0.0f)) return;
    if (m->prev_cursor) m->prev_cursor(window, x, y);
}

void on_button(GLFWwindow* window, int button, int action, int mods) {
    Impl* m = attachment_of(window);
    if (!m) return;
    m->mods = glfw_mods(mods);
    const PointerPhase phase = action == GLFW_RELEASE ? PointerPhase::Up : PointerPhase::Down;
    if (offer_pointer(*m, phase, glfw_button(button), 0.0f)) return;
    if (m->prev_button) m->prev_button(window, button, action, mods);
}

void on_scroll(GLFWwindow* window, double dx, double dy) {
    Impl* m = attachment_of(window);
    if (!m) return;
    if (offer_pointer(*m, PointerPhase::Wheel, PointerButton::None, static_cast<float>(dy))) return;
    if (m->prev_scroll) m->prev_scroll(window, dx, dy);
}

void track_modifier(Impl& m, int key, int action) {
    std::uint32_t bit = 0;
    switch (key) {
        case GLFW_KEY_LEFT_SHIFT:
        case GLFW_KEY_RIGHT_SHIFT: bit = kModShift; break;
        case GLFW_KEY_LEFT_CONTROL:
        case GLFW_KEY_RIGHT_CONTROL: bit = kModControl; break;
        case GLFW_KEY_LEFT_ALT:
        case GLFW_KEY_RIGHT_ALT: bit = kModAlt; break;
        case GLFW_KEY_LEFT_SUPER:
        case GLFW_KEY_RIGHT_SUPER: bit = kModMeta; break;
        default: return;
    }
    if (action == GLFW_RELEASE) {
        m.mods &= ~bit;
    } else {
        m.mods |= bit;
    }
}

void on_key(GLFWwindow* window, int key, int scancode, int action, int mods) {
    Impl* m = attachment_of(window);
    if (!m) return;
    m->mods = glfw_mods(mods);
    track_modifier(*m, key, action);
    bool used = false;
    if (m->input.key) {
        KeyEvent e;
        e.key       = glfw_key(key);
        e.pressed   = action != GLFW_RELEASE;
        e.modifiers = m->mods;
        used        = m->input.key(e);
    }
    if (!used && m->prev_key) m->prev_key(window, key, scancode, action, mods);
}

void on_char(GLFWwindow* window, unsigned int codepoint) {
    Impl* m = attachment_of(window);
    if (!m) return;
    const std::string text = utf8_of(codepoint);
    if (m->input.text && !text.empty() && m->input.text(text)) return;
    if (m->prev_char) m->prev_char(window, codepoint);
}

} // namespace

std::unique_ptr<GlfwAttachment> attach_glfw_with(GLFWwindow* window, ReviewInput input, const GlfwApi& api) {
    if (!window || attachment_of(window)) return nullptr;
    if (!api.set_cursor_pos || !api.set_mouse_button || !api.set_scroll || !api.set_key || !api.set_char) {
        return nullptr;
    }
    auto impl    = std::make_unique<Impl>();
    impl->window = window;
    impl->api    = api;
    impl->input  = std::move(input);
    // Registered before the callbacks go in, so the very first event finds its attachment.
    attachments()[window] = impl.get();
    impl->prev_cursor = api.set_cursor_pos(window, on_cursor);
    impl->prev_button = api.set_mouse_button(window, on_button);
    impl->prev_scroll = api.set_scroll(window, on_scroll);
    impl->prev_key    = api.set_key(window, on_key);
    impl->prev_char   = api.set_char(window, on_char);
    impl->attached    = true;
    return std::make_unique<GlfwAttachment>(std::move(impl));
}

} // namespace detail

GlfwAttachment::GlfwAttachment(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

GlfwAttachment::~GlfwAttachment() { detach(); }

void GlfwAttachment::set_pointer_transform(float scale, float offset_x, float offset_y) {
    impl_->scale    = scale > 0.0f ? scale : 1.0f;
    impl_->offset_x = offset_x;
    impl_->offset_y = offset_y;
}

void GlfwAttachment::detach() {
    Impl& m = *impl_;
    if (!m.attached) return;
    m.attached = false;
    m.api.set_cursor_pos(m.window, m.prev_cursor);
    m.api.set_mouse_button(m.window, m.prev_button);
    m.api.set_scroll(m.window, m.prev_scroll);
    m.api.set_key(m.window, m.prev_key);
    m.api.set_char(m.window, m.prev_char);
    detail::attachments().erase(m.window);
}

bool GlfwAttachment::attached() const { return impl_->attached; }

} // namespace ergo::live_review
