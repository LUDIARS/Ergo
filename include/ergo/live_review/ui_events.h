#pragma once
/// Input events the host hands to ReviewUi (§5.2). Coordinates are viewport logical px with the origin at the
/// top-left of the app's design viewport. Pure C++17: no Tela type crosses this header.

#include <cstdint>

namespace ergo::live_review {

enum class PointerPhase { Move, Down, Up, Cancel, Wheel };
enum class PointerButton { None, Primary, Secondary, Middle };

/// Modifier bits shared by pointer and key events.
constexpr std::uint32_t kModShift   = 1;
constexpr std::uint32_t kModControl = 2;
constexpr std::uint32_t kModAlt     = 4;
constexpr std::uint32_t kModMeta    = 8;

struct PointerEvent {
    PointerPhase  phase     = PointerPhase::Move;
    PointerButton button    = PointerButton::None;
    float         x         = 0.0f;
    float         y         = 0.0f;
    float         wheel_y   = 0.0f;  ///< notches; positive turns away from the user
    std::uint32_t modifiers = 0;
};

/// Keys the UI interprets. Printable characters arrive through on_text (committed text, IME included).
enum class Key { None, Tab, Enter, Escape, Backspace, Delete, Left, Right, Up, Down, Home, End, PageUp, PageDown, A };

struct KeyEvent {
    Key           key       = Key::None;
    bool          pressed   = true;  ///< a repeat is another pressed event
    std::uint32_t modifiers = 0;
};

} // namespace ergo::live_review
