/// ReviewUi: the layout tool (§17.2): eight handles, body drag, arrow keys. EG-LR-10: a refused apply puts the
/// frame back and makes no annotation.
#include "review_ui_impl.h"
#include "ui_text.h"

namespace ergo::live_review {

void ReviewUi::Impl::layout_pointer(const PointerEvent& e) {
    const PointPx p{e.x, e.y};
    switch (e.phase) {
        case PointerPhase::Down: {
            if (e.button != PointerButton::Primary) break;
            const ui::Handle h = layout_target ? ui::hit_handle(layout_rect, p) : ui::Handle::None;
            if (h == ui::Handle::None) {
                layout_pick(p);
                break;
            }
            layout_drag   = true;
            layout_moved  = false;
            layout_handle = h;
            layout_start  = layout_rect;
            drag_start    = p;
            tool_capture  = true;
            break;
        }
        case PointerPhase::Move: {
            if (!layout_drag || !layout_target) break;
            if (!layout_moved && ui::same_place(drag_start, p, 1.0f)) break;
            layout_moved = true;
            const RectPx next = ui::drag_rect(layout_start, layout_handle, p.x - drag_start.x, p.y - drag_start.y);
            // The app redraws at once (§17.2); a refusal keeps the frame where it was.
            if (session->apply_layout(*layout_target, next)) layout_rect = next;
            break;
        }
        case PointerPhase::Up:
            if (layout_drag) layout_finish();
            break;
        case PointerPhase::Cancel:
            if (layout_drag && layout_moved) layout_restore();
            layout_drag  = false;
            tool_capture = false;
            break;
        case PointerPhase::Wheel: break;
    }
}

void ReviewUi::Impl::layout_pick(PointPx p) {
    const std::vector<Boundary> stack = session->boundaries_at(p);
    for (const Boundary& b : stack) {
        if (deps.layout != nullptr && deps.layout->editable(b)) {
            layout_target = b;
            layout_rect   = b.rect;
            message.clear();
            return;
        }
    }
    layout_target.reset();
    message = stack.empty() ? std::string(ui::text::kNoBoundary) : std::string(ui::text::kNotEditable);
}

void ReviewUi::Impl::layout_finish() {
    layout_drag  = false;
    tool_capture = false;
    if (!layout_moved || !layout_target) return;
    const LayoutResult r = session->commit_layout(*layout_target, layout_rect, {});
    message = ui::message_for(r);
    if (r == LayoutResult::Refused || r == LayoutResult::OtherScene || r == LayoutResult::ShotLimit ||
        r == LayoutResult::AnnotationLimit) {
        layout_restore();  // EG-LR-10: back to where it was before this move
    }
}

void ReviewUi::Impl::layout_restore() {
    if (!layout_target) return;
    layout_rect = layout_start;
    bool annotated = false;
    for (const Annotation& a : session->annotations()) {
        annotated = annotated || (a.kind == AnnotationKind::Layout && a.target && a.target->id == layout_target->id);
    }
    // With an annotation the part goes back to its last committed place; without one the live override goes.
    if (annotated) {
        session->apply_layout(*layout_target, layout_start);
    } else {
        session->revert_layout(layout_target->id);
    }
}

bool ReviewUi::Impl::layout_key(const KeyEvent& e) {
    if (!layout_target || !ui::is_arrow(e.key)) return false;
    const RectPx next = ui::nudge(layout_rect, e.key, e.modifiers);
    const LayoutResult r = session->commit_layout(*layout_target, next, {});
    message = ui::message_for(r);
    if (r == LayoutResult::Committed || r == LayoutResult::Restored) layout_rect = next;
    return true;
}

} // namespace ergo::live_review
