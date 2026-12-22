/// ReviewUi: the red pen and the eraser (§6.2). The stroke being drawn stays out of the model (EG-LR-8).
#include "review_ui_impl.h"
#include "ui_text.h"

namespace ergo::live_review {

void ReviewUi::Impl::pen_pointer(const PointerEvent& e) {
    const PointPx p{e.x, e.y};
    switch (e.phase) {
        case PointerPhase::Down:
            if (e.button != PointerButton::Primary) break;
            if (note_kind == NoteKind::Select || note_kind == NoteKind::Edit) commit_note();
            if (session->begin_stroke(p)) {
                pen_down     = true;
                tool_capture = true;
            } else {
                message = ui::text::kStrokeLimit;
            }
            break;
        case PointerPhase::Move:
            if (pen_down) session->extend_stroke(p);
            break;
        case PointerPhase::Up:
        case PointerPhase::Cancel:
            if (!pen_down) break;
            if (e.phase == PointerPhase::Up) session->extend_stroke(p);
            pen_down     = false;
            tool_capture = false;
            // Strokes until the note is confirmed form one annotation (§6.2).
            if (session->end_stroke() && note_kind != NoteKind::Pen) open_note(NoteKind::Pen);
            break;
        case PointerPhase::Wheel: break;
    }
}

void ReviewUi::Impl::eraser_pointer(const PointerEvent& e) {
    const PointPx p{e.x, e.y};
    switch (e.phase) {
        case PointerPhase::Down:
            if (e.button != PointerButton::Primary) break;
            eraser_down  = true;
            tool_capture = true;
            erase(p);
            break;
        case PointerPhase::Move:
            if (eraser_down) erase(p);
            break;
        case PointerPhase::Up:
        case PointerPhase::Cancel:
            eraser_down  = false;
            tool_capture = false;
            break;
        case PointerPhase::Wheel: break;
    }
}

void ReviewUi::Impl::erase(PointPx p) {
    if (session->erase_at(p, options.eraser_radius_px) == 0) return;
    if (note_kind == NoteKind::Pen && session->pending_strokes() == 0) close_note();
    if (note_kind == NoteKind::Edit) {
        bool alive = false;
        for (const Annotation& a : session->annotations()) alive = alive || a.serial == note_serial;
        if (!alive) close_note();
    }
    if (layout_target && session->layout_override_count() == 0) layout_target.reset();
}

} // namespace ergo::live_review
