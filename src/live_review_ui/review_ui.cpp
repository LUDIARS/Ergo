/// ReviewUi: the facade, the input routing (§5.2, EG-LR-4) and the revision (EG-LR-8).
#include "ergo/live_review/review_ui.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "ergo/live_review/shot_encoder.h"
#include "review_ui_impl.h"

namespace ergo::live_review {

namespace {

constexpr float kBlinkSeconds = 0.5f;

::tela::PointerPhase phase_of(PointerPhase p) {
    switch (p) {
        case PointerPhase::Move: return ::tela::PointerPhase::move;
        case PointerPhase::Down: return ::tela::PointerPhase::down;
        case PointerPhase::Up: return ::tela::PointerPhase::up;
        case PointerPhase::Cancel: return ::tela::PointerPhase::cancel;
        case PointerPhase::Wheel: return ::tela::PointerPhase::wheel;
    }
    return ::tela::PointerPhase::move;
}

::tela::PointerButton button_of(PointerButton b) {
    switch (b) {
        case PointerButton::None: return ::tela::PointerButton::none;
        case PointerButton::Primary: return ::tela::PointerButton::primary;
        case PointerButton::Secondary: return ::tela::PointerButton::secondary;
        case PointerButton::Middle: return ::tela::PointerButton::middle;
    }
    return ::tela::PointerButton::none;
}

::tela::Key key_of(Key k) {
    switch (k) {
        case Key::None: return ::tela::Key::none;
        case Key::Tab: return ::tela::Key::tab;
        case Key::Enter: return ::tela::Key::enter;
        case Key::Escape: return ::tela::Key::escape;
        case Key::Backspace: return ::tela::Key::backspace;
        case Key::Delete: return ::tela::Key::delete_forward;
        case Key::Left: return ::tela::Key::left;
        case Key::Right: return ::tela::Key::right;
        case Key::Up: return ::tela::Key::up;
        case Key::Down: return ::tela::Key::down;
        case Key::Home: return ::tela::Key::home;
        case Key::End: return ::tela::Key::end;
        case Key::PageUp: return ::tela::Key::page_up;
        case Key::PageDown: return ::tela::Key::page_down;
        case Key::A: return ::tela::Key::a;
    }
    return ::tela::Key::none;
}

SessionDeps with_encoder(SessionDeps deps, IShotEncoder* own) {
    if (deps.encoder == nullptr) deps.encoder = own;
    return deps;
}

bool is_panel(const std::string& id) { return id == "lr.toolbar" || id == "lr.note"; }

} // namespace

ReviewUi::Impl::Impl(Config config, SessionDeps d, UiOptions o)
    : own_encoder(d.encoder == nullptr ? make_jpeg_shot_encoder() : nullptr),
      deps(with_encoder(std::move(d), own_encoder.get())),
      options(o),
      session(std::make_unique<Session>(std::move(config), deps)),
      dock(o.dock) {}

bool ReviewUi::Impl::active() const { return shown && session->enabled(); }

bool ReviewUi::Impl::point_over_ui(PointPx p) const {
    for (const auto& placed : runtime.elements()) {
        const bool takes = is_panel(placed.element.id) || placed.element.input != ::tela::InputPolicy::passthrough;
        if (takes && placed.clip.contains(p.x, p.y)) return true;
    }
    return false;
}

bool ReviewUi::Impl::forward_pointer(const PointerEvent& e) {
    if (e.phase == PointerPhase::Down) ++gesture;
    ::tela::HostPointerEvent t;
    t.sequence          = ++pointer_sequence;
    t.viewport_revision = runtime.viewport().revision;
    t.gesture_id        = gesture;
    t.phase             = phase_of(e.phase);
    t.button            = button_of(e.button);
    t.desktop_x         = static_cast<int>(std::lround(e.x * viewport.dpi_scale));
    t.desktop_y         = static_cast<int>(std::lround(e.y * viewport.dpi_scale));
    t.wheel_y           = e.wheel_y;
    t.modifiers         = e.modifiers;
    const bool used = runtime.pointer(t, ::tela::InputSource::native);
    run_actions();
    return used;
}

void ReviewUi::Impl::reset_tools() {
    hover.clear();
    hover_index   = 0;
    select_down   = false;
    select_free   = false;
    pen_down      = false;
    eraser_down   = false;
    layout_target.reset();
    layout_drag   = false;
    tool_capture  = false;
    confirm_discard = false;
}

void ReviewUi::Impl::refresh() {
    if (!session->in_redline() && note_kind != NoteKind::None) close_note();
    ui::Model next = build_model();
    bool changed = false;
    if (!declared || next != model) {
        declare(next);
        model    = std::move(next);
        declared = true;
        changed  = true;
        // A bottom dock needs the toolbar's height, known only after the first arrangement.
        const float wanted_height = toolbar_height;
        for (const auto& placed : runtime.elements()) {
            if (placed.element.id == "lr.toolbar") toolbar_height = placed.bounds.height > 0 ? placed.bounds.height : 0;
        }
        if (toolbar_height != wanted_height) {
            ui::Model again = build_model();
            if (again != model) {
                declare(again);
                model = std::move(again);
            }
        }
        if (focus_note && model.note.open) {
            runtime.focus("lr.note.field");
            focus_note = false;
        }
    }
    if (runtime.needs_frame()) {
        runtime.frame_presented();
        changed = true;
    }
    if (changed) ++revision;
}

ReviewUi::Impl&       review_ui_impl(ReviewUi& ui) { return *ui.impl_; }
const ReviewUi::Impl& review_ui_impl(const ReviewUi& ui) { return *ui.impl_; }

// ---------------------------------------------------------------------------------------------------------------

ReviewUi::ReviewUi(Config config, SessionDeps deps, UiOptions options)
    : impl_(std::make_unique<Impl>(std::move(config), std::move(deps), options)) {
    impl_->refresh();
}

ReviewUi::~ReviewUi() = default;

Session&       ReviewUi::session() { return *impl_->session; }
const Session& ReviewUi::session() const { return *impl_->session; }

void ReviewUi::set_viewport(const Viewport& v) {
    Impl& m = *impl_;
    Viewport fixed = v;
    if (!(fixed.dpi_scale >= 0.25f && fixed.dpi_scale <= 8.0f)) fixed.dpi_scale = 1.0f;
    fixed.width  = std::max(0, fixed.width);
    fixed.height = std::max(0, fixed.height);
    m.viewport = fixed;
    m.session->set_viewport(fixed);
    ::tela::Viewport t;
    t.host_id   = "ergo-live-review";
    t.view_id   = "viewport";
    t.revision  = ++m.viewport_revision;
    t.width     = static_cast<int>(std::lround(static_cast<float>(fixed.width) * fixed.dpi_scale));
    t.height    = static_cast<int>(std::lround(static_cast<float>(fixed.height) * fixed.dpi_scale));
    t.dpi_scale = fixed.dpi_scale;
    t.visible   = t.width > 0 && t.height > 0;
    t.focused   = true;
    m.runtime.viewport(std::move(t));
    m.refresh();
}

bool ReviewUi::on_pointer(const PointerEvent& e) {
    Impl& m = *impl_;
    if (!m.active()) return false;
    const bool    redline = m.session->in_redline();
    const PointPx p{e.x, e.y};
    const bool to_ui = m.ui_capture || m.runtime.captured() || (!m.tool_capture && m.point_over_ui(p));
    if (to_ui) {
        if (e.phase == PointerPhase::Down) m.ui_capture = true;
        m.forward_pointer(e);
        if (e.phase == PointerPhase::Up || e.phase == PointerPhase::Cancel) m.ui_capture = false;
    } else if (redline) {
        switch (m.tool) {
            case Tool::Select: m.select_pointer(e); break;
            case Tool::Pen: m.pen_pointer(e); break;
            case Tool::Eraser: m.eraser_pointer(e); break;
            case Tool::Layout: m.layout_pointer(e); break;
        }
    }
    m.refresh();
    // EG-LR-4: everything in redline mode; otherwise only the toolbar's pointer.
    return redline || to_ui;
}

bool ReviewUi::on_key(const KeyEvent& e) {
    Impl& m = *impl_;
    if (!m.active() || !m.session->in_redline()) return false;
    if (e.pressed) {
        const bool editing = m.note_kind != Impl::NoteKind::None && m.runtime.focused() == "lr.note.field";
        if (e.key == Key::Escape) {
            if (m.note_kind != Impl::NoteKind::None) m.cancel_note();
        } else if (editing) {
            m.runtime.key(::tela::HostKeyEvent{++m.key_sequence, key_of(e.key), true, e.modifiers});
            m.run_actions();
        } else if (e.key == Key::Enter && m.note_kind != Impl::NoteKind::None) {
            m.commit_note();  // Enter confirms the note even when the field lost the focus
        } else if (m.tool == Tool::Layout) {
            m.layout_key(e);
        }
    }
    m.refresh();
    return true;
}

bool ReviewUi::on_text(std::string_view utf8) {
    Impl& m = *impl_;
    if (!m.active() || !m.session->in_redline()) return false;
    if (m.note_kind != Impl::NoteKind::None) {
        if (m.runtime.focused() != "lr.note.field") m.runtime.focus("lr.note.field");
        m.runtime.text(::tela::HostTextEvent{++m.key_sequence, std::string(utf8)});
        m.run_actions();
    }
    m.refresh();
    return true;
}

void ReviewUi::tick(float real_dt) {
    Impl& m = *impl_;
    m.session->tick(real_dt);
    if (m.active() && m.note_kind != Impl::NoteKind::None && real_dt > 0.0f) {
        m.blink += real_dt;
        if (m.blink >= kBlinkSeconds) {
            m.blink = std::fmod(m.blink, kBlinkSeconds);
            ++m.revision;  // the caret blinks: the face is painted again (EG-LR-8)
        }
    }
    m.refresh();
}

Tool ReviewUi::tool() const { return impl_->tool; }

void ReviewUi::set_tool(Tool tool) {
    impl_->change_tool(tool);
    impl_->refresh();
}

bool ReviewUi::tool_available(Tool tool) const { return tool != Tool::Layout || impl_->deps.layout != nullptr; }

void ReviewUi::set_dock(Dock dock) {
    impl_->dock = dock;
    impl_->refresh();
}

Dock ReviewUi::dock() const { return impl_->dock; }

void ReviewUi::set_collapsed(bool collapsed) {
    impl_->collapsed = collapsed;
    impl_->refresh();
}

bool ReviewUi::collapsed() const { return impl_->collapsed; }

bool               ReviewUi::note_open() const { return impl_->note_kind != Impl::NoteKind::None; }
const std::string& ReviewUi::note_text() const { return impl_->note_text; }
const std::string& ReviewUi::message() const { return impl_->message; }
bool               ReviewUi::shown() const { return impl_->shown; }

void ReviewUi::hide(std::string reason) {
    Impl& m = *impl_;
    m.shown         = false;
    m.hidden_reason = std::move(reason);
    m.ui_capture    = false;
    m.tool_capture  = false;
    m.refresh();
}

const std::string& ReviewUi::hidden_reason() const { return impl_->hidden_reason; }
std::uint64_t      ReviewUi::revision() const { return impl_->revision; }

LiveStroke ReviewUi::live_stroke() const {
    LiveStroke s;
    if (impl_->active() && impl_->pen_down) s.points = impl_->session->live_stroke_points();
    return s;
}

std::optional<RectPx> ReviewUi::element_rect(std::string_view id) const {
    for (const auto& placed : impl_->runtime.elements()) {
        if (placed.element.id == id) {
            return RectPx{placed.bounds.x, placed.bounds.y, placed.bounds.width, placed.bounds.height};
        }
    }
    return std::nullopt;
}

std::vector<std::string> ReviewUi::element_ids() const {
    std::vector<std::string> ids;
    for (const auto& placed : impl_->runtime.elements()) ids.push_back(placed.element.id);
    return ids;
}

bool ReviewUi::over_ui(PointPx point) const { return impl_->active() && impl_->point_over_ui(point); }

} // namespace ergo::live_review
