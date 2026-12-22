#pragma once
/// ReviewUi's state (private to ergo_live_review_ui and _surface). The member functions are spread over
/// review_ui.cpp (facade and input routing), ui_actions.cpp (toolbar actions and the note editor),
/// select_tool.cpp, stroke_tools.cpp (pen and eraser), layout_tool.cpp, ui_model_builder.cpp and
/// ui_document.cpp (model → Tela document).

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <tela/runtime.hpp>

#include "clever_select.h"
#include "ergo/live_review/review_ui.h"
#include "layout_handles.h"
#include "ui_model.h"

namespace ergo::live_review {

struct ReviewUi::Impl {
    enum class NoteKind { None, Select, Pen, Edit };

    Impl(Config config, SessionDeps deps, UiOptions options);

    // ---- owned parts --------------------------------------------------------
    std::unique_ptr<IShotEncoder> own_encoder;
    SessionDeps                   deps;
    UiOptions                     options;
    std::unique_ptr<Session>      session;
    ::tela::Runtime               runtime;

    // ---- view -------------------------------------------------------------
    Viewport      viewport;
    Tool          tool         = Tool::Select;
    Dock          dock         = Dock::TopRight;
    bool          collapsed    = false;
    bool          jump_open    = false;
    bool          confirm_discard = false;
    bool          shown        = true;
    std::string   hidden_reason;
    std::string   message;

    // ---- note editor (§6.2) ---------------------------------------------------
    NoteKind                       note_kind   = NoteKind::None;
    std::string                    note_text;
    std::uint32_t                  note_serial = 0;  ///< NoteKind::Edit
    std::optional<ui::SelectCandidate> select;       ///< NoteKind::Select
    bool                           focus_note  = false;

    // ---- tools ------------------------------------------------------------------
    std::vector<Boundary> hover;
    std::size_t           hover_index = 0;
    bool                  select_down = false;
    bool                  select_free = false;
    bool                  select_shift = false;
    PointPx               drag_start;
    PointPx               drag_now;
    bool                  pen_down    = false;
    bool                  eraser_down = false;
    std::optional<Boundary> layout_target;
    RectPx                layout_rect;        ///< where the target is shown now
    bool                  layout_drag  = false;
    bool                  layout_moved = false;
    ui::Handle            layout_handle = ui::Handle::None;
    RectPx                layout_start;
    bool                  tool_capture = false;  ///< a tool owns the pointer until release
    bool                  ui_capture   = false;  ///< the Tela UI owns the pointer until release

    // ---- Tela bookkeeping -------------------------------------------------
    std::vector<std::string> actions;  ///< ids queued by Tela callbacks, run after the event
    ui::Model                model;
    bool                     declared = false;
    float                    toolbar_height = 0.0f;
    std::uint64_t            revision = 1;
    std::uint64_t            pointer_sequence = 0;
    std::uint64_t            key_sequence = 0;
    std::uint64_t            gesture = 0;
    std::uint64_t            viewport_revision = 0;
    float                    blink = 0.0f;

    // review_ui.cpp
    bool active() const;
    bool point_over_ui(PointPx p) const;
    bool forward_pointer(const PointerEvent& e);
    void refresh();
    void reset_tools();

    // ui_actions.cpp
    void run_actions();
    void run_action(const std::string& id);
    void open_note(NoteKind kind, std::uint32_t serial = 0);
    void commit_note();
    void cancel_note();
    void close_note();
    void commit_pending();
    void change_tool(Tool next);
    void leave_redline();

    // select_tool.cpp
    void select_pointer(const PointerEvent& e);
    void select_click(PointPx p);
    void select_wheel(const PointerEvent& e);

    // stroke_tools.cpp
    void pen_pointer(const PointerEvent& e);
    void eraser_pointer(const PointerEvent& e);
    void erase(PointPx p);

    // layout_tool.cpp
    void layout_pointer(const PointerEvent& e);
    bool layout_key(const KeyEvent& e);
    void layout_pick(PointPx p);
    void layout_finish();
    void layout_restore();

    // ui_model_builder.cpp
    ui::Model build_model() const;

    // ui_document.cpp
    void declare(const ui::Model& m);
};

ReviewUi::Impl&       review_ui_impl(ReviewUi& ui);
const ReviewUi::Impl& review_ui_impl(const ReviewUi& ui);

} // namespace ergo::live_review
