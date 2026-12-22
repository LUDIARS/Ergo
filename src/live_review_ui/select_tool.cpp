/// ReviewUi: the clever selection tool (§6.2).
#include <cmath>

#include "review_ui_impl.h"
#include "ui_text.h"

namespace ergo::live_review {

void ReviewUi::Impl::select_pointer(const PointerEvent& e) {
    const PointPx p{e.x, e.y};
    switch (e.phase) {
        case PointerPhase::Move:
            if (select_down) {
                drag_now = p;
                if (!select_free && !ui::same_place(drag_start, p)) select_free = true;
            } else {
                std::vector<Boundary> now = session->boundaries_at(p);
                hover_index = ui::keep_index(hover, hover_index, now);
                hover       = std::move(now);
            }
            break;
        case PointerPhase::Down:
            if (e.button != PointerButton::Primary) break;
            select_down  = true;
            tool_capture = true;
            select_shift = (e.modifiers & kModShift) != 0;
            select_free  = false;
            drag_start = drag_now = p;
            break;
        case PointerPhase::Up: {
            if (!select_down) break;
            select_down  = false;
            tool_capture = false;
            drag_now     = p;
            if (select_free) {
                select_free = false;
                const RectPx r = ui::rect_between(drag_start, drag_now);
                if (r.w >= ui::kMinFreeRectPx && r.h >= ui::kMinFreeRectPx) {
                    commit_pending();
                    select = ui::SelectCandidate::free_rect(r);
                    open_note(NoteKind::Select);
                }
            } else if (!select_shift) {
                select_click(p);
            }
            break;
        }
        case PointerPhase::Wheel: select_wheel(e); break;
        case PointerPhase::Cancel:
            select_down  = false;
            select_free  = false;
            tool_capture = false;
            break;
    }
}

void ReviewUi::Impl::select_click(PointPx p) {
    // The same place again widens the waiting selection to its parent boundary.
    if (note_kind == NoteKind::Select && select && select->has_target() && ui::same_place(select->click(), p)) {
        select->widen();
        return;
    }
    std::vector<Boundary> stack = session->boundaries_at(p);
    if (stack.empty()) {
        message = ui::text::kNoBoundary;
        return;
    }
    const std::size_t index = ui::keep_index(hover, hover_index, stack);
    commit_pending();
    select = ui::SelectCandidate::boundaries(std::move(stack), index, p);
    open_note(NoteKind::Select);
    message.clear();
}

void ReviewUi::Impl::select_wheel(const PointerEvent& e) {
    if (e.wheel_y == 0.0f) return;
    const bool widen = e.wheel_y > 0.0f;
    if (note_kind == NoteKind::Select && select && select->has_target()) {
        if (widen) {
            select->widen();
        } else {
            select->narrow();
        }
        return;
    }
    if (hover.empty()) return;
    if (widen && hover_index + 1 < hover.size()) ++hover_index;
    if (!widen && hover_index > 0) --hover_index;
}

} // namespace ergo::live_review
