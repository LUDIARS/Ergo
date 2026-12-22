#pragma once
/// The layout tool's frame (§17.2, §6.2): eight handles around the target, moving the body, resizing by a
/// handle, and the arrow keys (1 px, Shift 10 px). Pure logic, viewport px.

#include <array>

#include "ergo/live_review/types.h"
#include "ergo/live_review/ui_events.h"

namespace ergo::live_review::ui {

enum class Handle { None, Body, N, NE, E, SE, S, SW, W, NW };

/// Side of a handle square (px) and the smallest size a resize keeps.
constexpr float kHandleSizePx  = 8.0f;
constexpr float kMinLayoutSize = 4.0f;

/// The handle squares in the order N, NE, E, SE, S, SW, W, NW.
std::array<RectPx, 8> handle_rects(const RectPx& rect, float size = kHandleSizePx);
constexpr std::array<Handle, 8> kHandleOrder{Handle::N,  Handle::NE, Handle::E, Handle::SE,
                                             Handle::S,  Handle::SW, Handle::W, Handle::NW};

/// The handle under the point; Body inside the rect; None elsewhere. Handles win over the body.
Handle hit_handle(const RectPx& rect, PointPx point, float size = kHandleSizePx);

/// The rect after dragging `handle` by (dx, dy) from `start`. Body moves; edges resize, keeping at least
/// kMinLayoutSize (the opposite edge stays put).
RectPx drag_rect(const RectPx& start, Handle handle, float dx, float dy);

/// Arrow keys move by 1 px, with Shift 10 px. Other keys return the rect unchanged.
RectPx nudge(const RectPx& rect, Key key, std::uint32_t modifiers);
bool   is_arrow(Key key);

} // namespace ergo::live_review::ui
