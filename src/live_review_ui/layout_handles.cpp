/// The layout tool's handles (§17.2).
#include "layout_handles.h"

#include <algorithm>

namespace ergo::live_review::ui {

namespace {

bool inside(const RectPx& r, PointPx p) { return p.x >= r.x && p.y >= r.y && p.x <= r.x + r.w && p.y <= r.y + r.h; }

bool moves_left(Handle h) { return h == Handle::W || h == Handle::NW || h == Handle::SW; }
bool moves_right(Handle h) { return h == Handle::E || h == Handle::NE || h == Handle::SE; }
bool moves_top(Handle h) { return h == Handle::N || h == Handle::NE || h == Handle::NW; }
bool moves_bottom(Handle h) { return h == Handle::S || h == Handle::SE || h == Handle::SW; }

} // namespace

std::array<RectPx, 8> handle_rects(const RectPx& r, float size) {
    const float h  = size * 0.5f;
    const float cx = r.x + r.w * 0.5f;
    const float cy = r.y + r.h * 0.5f;
    const float x1 = r.x + r.w;
    const float y1 = r.y + r.h;
    return {RectPx{cx - h, r.y - h, size, size}, RectPx{x1 - h, r.y - h, size, size},
            RectPx{x1 - h, cy - h, size, size},  RectPx{x1 - h, y1 - h, size, size},
            RectPx{cx - h, y1 - h, size, size},  RectPx{r.x - h, y1 - h, size, size},
            RectPx{r.x - h, cy - h, size, size}, RectPx{r.x - h, r.y - h, size, size}};
}

Handle hit_handle(const RectPx& rect, PointPx point, float size) {
    const auto rects = handle_rects(rect, size);
    for (std::size_t i = 0; i < rects.size(); ++i) {
        if (inside(rects[i], point)) return kHandleOrder[i];
    }
    return inside(rect, point) ? Handle::Body : Handle::None;
}

RectPx drag_rect(const RectPx& start, Handle handle, float dx, float dy) {
    if (handle == Handle::Body) return RectPx{start.x + dx, start.y + dy, start.w, start.h};
    if (handle == Handle::None) return start;
    float left   = start.x;
    float top    = start.y;
    float right  = start.x + start.w;
    float bottom = start.y + start.h;
    if (moves_left(handle)) left = std::min(left + dx, right - kMinLayoutSize);
    if (moves_right(handle)) right = std::max(right + dx, left + kMinLayoutSize);
    if (moves_top(handle)) top = std::min(top + dy, bottom - kMinLayoutSize);
    if (moves_bottom(handle)) bottom = std::max(bottom + dy, top + kMinLayoutSize);
    return RectPx{left, top, right - left, bottom - top};
}

bool is_arrow(Key key) { return key == Key::Left || key == Key::Right || key == Key::Up || key == Key::Down; }

RectPx nudge(const RectPx& rect, Key key, std::uint32_t modifiers) {
    const float step = (modifiers & kModShift) != 0 ? 10.0f : 1.0f;
    RectPx r = rect;
    switch (key) {
        case Key::Left: r.x -= step; break;
        case Key::Right: r.x += step; break;
        case Key::Up: r.y -= step; break;
        case Key::Down: r.y += step; break;
        default: break;
    }
    return r;
}

} // namespace ergo::live_review::ui
