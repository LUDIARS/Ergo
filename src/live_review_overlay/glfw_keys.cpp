/// GLFW key / button / modifier values → the live review's input events.
#include "glfw_router.h"

namespace ergo::live_review::detail {

Key glfw_key(int key) {
    switch (key) {
        case GLFW_KEY_TAB: return Key::Tab;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER: return Key::Enter;
        case GLFW_KEY_ESCAPE: return Key::Escape;
        case GLFW_KEY_BACKSPACE: return Key::Backspace;
        case GLFW_KEY_DELETE: return Key::Delete;
        case GLFW_KEY_LEFT: return Key::Left;
        case GLFW_KEY_RIGHT: return Key::Right;
        case GLFW_KEY_UP: return Key::Up;
        case GLFW_KEY_DOWN: return Key::Down;
        case GLFW_KEY_HOME: return Key::Home;
        case GLFW_KEY_END: return Key::End;
        case GLFW_KEY_PAGE_UP: return Key::PageUp;
        case GLFW_KEY_PAGE_DOWN: return Key::PageDown;
        case GLFW_KEY_A: return Key::A;
        default: return Key::None;  // still offered: in redline mode the live review takes every key
    }
}

std::uint32_t glfw_mods(int mods) {
    std::uint32_t out = 0;
    if (mods & GLFW_MOD_SHIFT) out |= kModShift;
    if (mods & GLFW_MOD_CONTROL) out |= kModControl;
    if (mods & GLFW_MOD_ALT) out |= kModAlt;
    if (mods & GLFW_MOD_SUPER) out |= kModMeta;
    return out;
}

PointerButton glfw_button(int button) {
    switch (button) {
        case GLFW_MOUSE_BUTTON_LEFT: return PointerButton::Primary;
        case GLFW_MOUSE_BUTTON_RIGHT: return PointerButton::Secondary;
        case GLFW_MOUSE_BUTTON_MIDDLE: return PointerButton::Middle;
        default: return PointerButton::None;
    }
}

std::string utf8_of(unsigned int cp) {
    std::string out;
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return out;
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return out;
}

} // namespace ergo::live_review::detail
