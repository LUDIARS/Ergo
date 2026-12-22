/// ReviewUi: the model of what is shown (§6.1 toolbar, §6.2 redline marks and list, §17.2 layout frame).
#include <algorithm>
#include <string>

#include "ergo/live_review/stroke.h"
#include "marks_geometry.h"
#include "review_ui_impl.h"
#include "ui_text.h"

namespace ergo::live_review {

namespace {

constexpr float kMargin    = 8.0f;
constexpr float kNoteWidth = 260.0f;
constexpr float kNoteHeight = 110.0f;  // room the note editor takes, for placing it

const ui::Rgba kAccent{110, 160, 230, 255};
const ui::Rgba kHover{110, 160, 230, 160};
const ui::Rgba kRed{230, 40, 40, 255};

ui::Item button(std::string id, std::string label, float weight = 1.0f) {
    ui::Item i;
    i.kind   = ui::Item::Kind::Button;
    i.id     = std::move(id);
    i.label  = std::move(label);
    i.weight = weight;
    return i;
}

ui::Item text(std::string id, std::string label, float weight = 1.0f) {
    ui::Item i;
    i.kind   = ui::Item::Kind::Text;
    i.id     = std::move(id);
    i.label  = std::move(label);
    i.weight = weight;
    return i;
}

ui::Item status(std::string id, std::string label, int tone) {
    ui::Item i;
    i.kind  = ui::Item::Kind::Status;
    i.id    = std::move(id);
    i.label = std::move(label);
    i.tone  = tone;
    return i;
}

ui::Item list_item(std::string id, std::string label, std::string detail, bool selected, float weight = 1.0f) {
    ui::Item i;
    i.kind     = ui::Item::Kind::ListItem;
    i.id       = std::move(id);
    i.label    = std::move(label);
    i.detail   = std::move(detail);
    i.selected = selected;
    i.weight   = weight;
    return i;
}

const char* kind_name(AnnotationKind k) {
    switch (k) {
        case AnnotationKind::Select: return "選択";
        case AnnotationKind::Pen: return "赤ペン";
        case AnnotationKind::Layout: return "配置";
    }
    return "";
}

RectPx bounds_of(const std::vector<PointPx>& points) {
    if (points.empty()) return {};
    float x0 = points.front().x, y0 = points.front().y, x1 = x0, y1 = y0;
    for (const auto& p : points) {
        x0 = std::min(x0, p.x);
        y0 = std::min(y0, p.y);
        x1 = std::max(x1, p.x);
        y1 = std::max(y1, p.y);
    }
    return RectPx{x0, y0, x1 - x0, y1 - y0};
}

RectPx anchor_of(const Annotation& a, const Viewport& vp) {
    if (a.to_rect) return denormalize_rect(*a.to_rect, vp);
    if (a.rect) return denormalize_rect(*a.rect, vp);
    std::vector<PointPx> pts;
    for (const Stroke& s : a.strokes) {
        for (std::size_t i = 0; i + 1 < s.size(); i += 2) {
            pts.push_back(PointPx{static_cast<float>(s[i]) * static_cast<float>(vp.width) / 10000.0f,
                                  static_cast<float>(s[i + 1]) * static_cast<float>(vp.height) / 10000.0f});
        }
    }
    return bounds_of(pts);
}

/// Below the anchor when it fits, else above; always inside the viewport.
void place_note(ui::NoteEditor& note, const RectPx& anchor, float width, float height) {
    float x = anchor.x;
    float y = anchor.y + anchor.h + kMargin;
    if (y + kNoteHeight > height) y = anchor.y - kNoteHeight - kMargin;
    note.x = std::clamp(x, 0.0f, std::max(0.0f, width - kNoteWidth));
    note.y = std::clamp(y, 0.0f, std::max(0.0f, height - kNoteHeight));
}

} // namespace

ui::Model ReviewUi::Impl::build_model() const {
    ui::Model m;
    if (!active()) return m;
    m.shown  = true;
    m.width  = static_cast<float>(viewport.width);
    m.height = static_cast<float>(viewport.height);
    const SessionStatus st = session->status();
    const bool redline = st.redline;

    // ---- toolbar position (§6.1) -------------------------------------------------
    m.toolbar_w = std::max(120.0f, std::min(options.toolbar_width, m.width - 2.0f * kMargin));
    const float th = toolbar_height;
    switch (dock) {
        case Dock::TopLeft: case Dock::Left: case Dock::BottomLeft: m.toolbar_x = kMargin; break;
        case Dock::TopCenter: case Dock::BottomCenter: m.toolbar_x = (m.width - m.toolbar_w) * 0.5f; break;
        default: m.toolbar_x = m.width - m.toolbar_w - kMargin; break;
    }
    switch (dock) {
        case Dock::Left: case Dock::Right: m.toolbar_y = (m.height - th) * 0.5f; break;
        case Dock::BottomLeft: case Dock::BottomCenter: case Dock::BottomRight: m.toolbar_y = m.height - th - kMargin; break;
        default: m.toolbar_y = kMargin; break;
    }
    m.toolbar_x = std::max(0.0f, m.toolbar_x);
    m.toolbar_y = std::max(0.0f, m.toolbar_y);

    // ---- toolbar rows ---------------------------------------------------------------
    {
        ui::Row head;
        head.push_back(button("lr.collapse", collapsed ? ui::text::kExpand : ui::text::kCollapse, 0.4f));
        if (st.can_pause) {
            head.push_back(button("lr.pause", st.paused_by_user ? ui::text::kPlay : ui::text::kPause));
        } else {
            head.push_back(text("lr.pause.none", ui::text::kCannotPause));
        }
        head.push_back(redline ? button("lr.exit", ui::text::kExit) : button("lr.redline", ui::text::kRedline));
        m.rows.push_back(std::move(head));
    }
    if (!collapsed) {
        {
            std::string state = st.paused_by_user ? ui::text::kPaused
                              : st.paused_by_others ? ui::text::kPausedOthers
                              : ui::text::kRunning;
            ui::Row row{status("lr.state", state, st.paused ? 2 : 1)};
            if (!st.scene_name.empty()) row.push_back(text("lr.scene", st.scene_name));
            m.rows.push_back(std::move(row));
        }
        if (redline) {
            ui::Row tools{list_item("lr.tool.select", ui::text::kSelect, {}, tool == Tool::Select),
                          list_item("lr.tool.pen", ui::text::kPen, {}, tool == Tool::Pen),
                          list_item("lr.tool.eraser", ui::text::kEraser, {}, tool == Tool::Eraser)};
            if (deps.layout != nullptr) tools.push_back(list_item("lr.tool.layout", ui::text::kLayout, {}, tool == Tool::Layout));
            m.rows.push_back(std::move(tools));
            ui::Row act;
            if (st.annotations > 0) {  // EG-LR-2: no submit control without annotations
                act.push_back(st.capture_pending ? text("lr.capturing", ui::text::kCapturing)
                                                 : button("lr.submit", ui::submit_label(st.annotations), 2.0f));
            }
            if (confirm_discard) {
                act.push_back(button("lr.discard.yes", ui::text::kDiscardYes));
                act.push_back(button("lr.discard.no", ui::text::kDiscardNo));
            } else {
                act.push_back(button("lr.discard", ui::text::kDiscard));
            }
            m.rows.push_back(std::move(act));
            const auto& list = session->annotations();
            for (std::size_t i = 0; i < list.size(); ++i) {
                const Annotation& a = list[i];
                const std::string sid = std::to_string(a.serial);
                m.rows.push_back(ui::Row{
                    list_item("lr.list." + sid, std::to_string(i + 1) + ". " + kind_name(a.kind),
                              a.note.empty() ? std::string("(注釈なし)") : a.note,
                              note_kind == NoteKind::Edit && note_serial == a.serial, 4.0f),
                    button("lr.list.del." + sid, "×", 1.0f)});
            }
        } else {
            m.rows.push_back(ui::Row{st.jump_available ? button("lr.jump", ui::text::kJump)
                                                       : text("lr.jump.none", ui::text::kNoJump),
                                     button("lr.autopause", ui::auto_pause_label(st.auto_pause), 2.0f)});
            if (jump_open && st.jump_available) {
                const auto targets = session->jump_targets();
                for (std::size_t i = 0; i < targets.size(); ++i) {
                    m.rows.push_back(ui::Row{list_item("lr.jump.item." + std::to_string(i), targets[i].label, {}, false)});
                }
            }
            if (!st.last_task_id.empty()) m.rows.push_back(ui::Row{text("lr.task", "登録: " + st.last_task_id)});
        }
        const std::size_t pending = st.outbox_queued + st.outbox_failed + st.outbox_needs_config;
        if (pending > 0) {
            m.rows.push_back(ui::Row{text("lr.outbox", ui::outbox_label(st), 2.0f), button("lr.retry", ui::text::kRetry)});
        }
        if (st.layout_overrides > 0) {
            m.rows.push_back(ui::Row{text("lr.trial", ui::trial_label(st.layout_overrides)),
                                     button("lr.revert_all", ui::text::kRevertAll)});
        }
        // §5.5: never let the reviewer believe device input is stopped when it is not.
        if (!st.input_gate_available) m.rows.push_back(ui::Row{status("lr.no_gate", ui::text::kNoInputGate, 2)});
        if (!message.empty()) m.rows.push_back(ui::Row{text("lr.message", message)});
    }
    if (!redline) return m;

    // ---- marks (§6.2) -------------------------------------------------------------------
    ui::MarkStyle style;
    const auto& list = session->annotations();
    for (std::size_t i = 0; i < list.size(); ++i) {
        const Annotation& a = list[i];
        ui::add_mark_shapes(m.shapes, m.numbers, static_cast<int>(i + 1), a.kind, a.rect, a.to_rect, a.strokes,
                            viewport, style);
    }
    for (const auto& s : session->pending_stroke_points()) {
        ui::Shape line;
        line.kind   = ui::Shape::Kind::Polyline;
        line.points = s;
        line.color  = kRed;
        line.width  = style.line;
        m.shapes.push_back(std::move(line));
    }
    if (tool == Tool::Select) {
        if (select_down && select_free) {
            m.shapes.push_back(ui::frame_shape(ui::rect_between(drag_start, drag_now), kAccent, 1.5f, true));
        } else if (!hover.empty() && !(select && select->has_target())) {
            m.shapes.push_back(ui::frame_shape(hover[std::min(hover_index, hover.size() - 1)].rect, kHover, 2.0f));
        }
        if (select) m.shapes.push_back(ui::frame_shape(select->rect(), kAccent, 2.0f));
    }
    if (tool == Tool::Layout && layout_target) {
        m.shapes.push_back(ui::frame_shape(layout_rect, kAccent, 1.5f));
        for (const RectPx& h : ui::handle_rects(layout_rect)) {
            ui::Shape s;
            s.kind  = ui::Shape::Kind::Handle;
            s.rect  = h;
            s.color = kAccent;
            m.shapes.push_back(s);
        }
    }

    // ---- note editor ------------------------------------------------------------------------
    if (note_kind != NoteKind::None) {
        m.note.open = true;
        m.note.text = note_text;
        RectPx anchor;
        switch (note_kind) {
            case NoteKind::Select:
                m.note.title = "選択の注釈";
                if (select) anchor = select->rect();
                break;
            case NoteKind::Pen: {
                m.note.title = "赤ペンの注釈";
                std::vector<PointPx> pts;
                for (const auto& s : session->pending_stroke_points()) pts.insert(pts.end(), s.begin(), s.end());
                anchor = bounds_of(pts);
                break;
            }
            case NoteKind::Edit:
                for (std::size_t i = 0; i < list.size(); ++i) {
                    if (list[i].serial != note_serial) continue;
                    m.note.title = "指摘 " + std::to_string(i + 1) + " の注釈";
                    anchor       = anchor_of(list[i], viewport);
                }
                break;
            case NoteKind::None: break;
        }
        place_note(m.note, anchor, m.width, m.height);
    }
    return m;
}

} // namespace ergo::live_review
