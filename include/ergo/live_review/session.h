#pragma once
/// The live review state machine (§5.3). Main thread only. Coordinates are viewport logical px.
///
///   playing ⇄ paused          (the pause button: user_pause)
///   normal  ⇄ redline mode    (auto pause ON: redline_pause while inside)
///
/// EG-LR-1  only the pause requests the session took are released by it.
/// EG-LR-2  submit() exists only with one annotation or more.
/// EG-LR-3  the body is fixed and stored in the outbox before it is sent.
/// EG-LR-4  inside redline mode IInputGate::set_blocked(true); every way out calls set_blocked(false).
/// EG-LR-5  sending runs on the task runner; results arrive in tick().
/// EG-LR-6  leaving redline mode keeps the annotations; only discard() drops them.
/// EG-LR-9..12  layout overrides (§17): in-process only, refused apply makes no annotation, apply works
///              while paused, one layout annotation per part.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ergo/live_review/annotation.h"
#include "ergo/live_review/config.h"
#include "ergo/live_review/outbox.h"
#include "ergo/live_review/providers.h"
#include "ergo/live_review/task_runner.h"
#include "ergo/live_review/transport.h"
#include "ergo/live_review/types.h"

namespace ergo::live_review {

/// Providers (all optional, none owned; each must outlive the session).
struct SessionDeps {
    IPauseSource*                pause      = nullptr;  ///< default: world_time_pause()
    IInputGate*                  input_gate = nullptr;
    ITransport*                  transport  = nullptr;
    IFrameCapture*               capture    = nullptr;
    IShotEncoder*                encoder    = nullptr;
    ILayoutEditor*               layout     = nullptr;
    IJumpProvider*               jump       = nullptr;
    std::shared_ptr<ITaskRunner> runner;                ///< default: make_thread_runner() on the first send
    std::function<std::string()> new_uuid;              ///< default: random UUID v4
    std::function<std::string()> now_iso8601;           ///< default: system clock, UTC, milliseconds
};

enum class AddResult {
    Added,
    Disabled,
    NotInRedline,
    ShotLimit,        ///< a new shot is needed but 8 exist (§6.2): submit first
    AnnotationLimit,  ///< 64 annotations
    StrokeLimit,      ///< 32 strokes per annotation / 256 strokes / 16384 points per submission
    Empty,            ///< nothing to commit (no stroke, empty rect)
};

enum class LayoutResult {
    Committed,      ///< annotation created or its toRect updated
    Restored,       ///< back at the original place: annotation and override removed
    Refused,        ///< apply() returned empty (EG-LR-10): no annotation
    NotEditable,    ///< no ILayoutEditor or editable() is false
    OtherScene,     ///< the same target id already has a layout annotation in another scene
    ShotLimit,
    AnnotationLimit,
    Disabled,
    NotInRedline,
};

enum class SubmitResult {
    Queued,          ///< stored in the outbox and handed to the sender
    Disabled,
    NoAnnotations,   ///< EG-LR-2
    NothingToSend,   ///< only layout annotations, and Config::send_layout is off
    CapturePending,  ///< a shot is still waiting for its image ("撮影中")
    OutboxFull,      ///< 20 entries / 64 MiB (§5.3)
    NotConfigured,   ///< no transport, or the URL / project id fails §11
    StorageFailed,   ///< the outbox file could not be written
};

struct SessionStatus {
    bool        enabled              = false;
    bool        paused               = false;  ///< world time is paused (any request)
    bool        paused_by_user       = false;  ///< the pause button holds a request
    bool        paused_by_others     = false;  ///< paused by requests this session does not hold
    bool        can_pause            = true;   ///< false once the pause source returned 0
    bool        redline              = false;
    bool        auto_pause           = true;
    bool        input_gate_available = false;  ///< false: "このアプリは機器の入力を止められません" (§5.5)
    bool        capture_available    = false;
    bool        capture_pending      = false;
    bool        layout_available     = false;
    bool        jump_available       = false;
    std::size_t annotations          = 0;
    std::size_t shots                = 0;
    std::size_t layout_overrides     = 0;      ///< "試し置き N 件"
    std::size_t outbox_queued        = 0;      ///< queued / sending / waiting for resend
    std::size_t outbox_failed        = 0;
    std::size_t outbox_needs_config  = 0;
    std::string last_submission_id;            ///< clientSubmissionId of the last queued submission
    std::string last_task_id;                  ///< id Pf returned for the last delivered submission
    std::string scene_name;
};

class Session {
public:
    Session(Config config, SessionDeps deps);
    /// Leaves redline mode (unblocks input) and releases every pause request the session holds.
    ~Session();

    Session(const Session&)            = delete;
    Session& operator=(const Session&) = delete;

    bool          enabled() const;
    const Config& config() const;

    // ---- host context ----------------------------------------------------
    void set_viewport(const Viewport& viewport);
    const Viewport& viewport() const;
    /// Scene changes move the layout overrides (§17.2): the old scene's are reverted, the new scene's
    /// applied again.
    void set_scene(const SceneRef& scene);
    const SceneRef& scene() const;
    /// Boundary providers are queried in registration order (UI → world).
    void add_boundary_provider(const IBoundaryProvider* provider);
    std::vector<Boundary> boundaries_at(PointPx point) const;

    // ---- pause / redline (§5.3, §5.5) -----------------------------------------
    /// The pause button. False when the app cannot pause (the pause source returned 0).
    bool set_user_paused(bool paused);
    void set_auto_pause(bool on);
    void enter_redline();
    void exit_redline();          ///< keeps annotations (EG-LR-6)
    void discard();               ///< drops annotations, reverts every override, leaves redline mode
    void close();                 ///< leaves redline mode and releases every pause request it holds
    bool in_redline() const;

    // ---- annotations (§6.2) ----------------------------------------------
    AddResult add_select(const RectPx& rect, const Boundary* target, std::string_view note);
    bool      begin_stroke(PointPx point);
    void      extend_stroke(PointPx point);
    bool      end_stroke();       ///< simplifies and keeps the stroke in the open pen group
    AddResult commit_pen(std::string_view note);
    void      cancel_pen();
    std::size_t pending_strokes() const;
    /// The simplified strokes of the open pen group (viewport px), for drawing them before the note.
    const std::vector<std::vector<PointPx>>& pending_stroke_points() const;
    /// The stroke being drawn (raw viewport px); empty when not stroking (ReviewUi::live_stroke, EG-LR-8).
    const std::vector<PointPx>& live_stroke_points() const;
    /// The eraser: strokes within `radius_px`, select frames touched, layout annotations touched (reverted).
    std::size_t erase_at(PointPx point, float radius_px);
    bool remove_annotation(std::uint32_t serial);
    bool set_note(std::uint32_t serial, std::string_view note);
    const std::vector<Annotation>& annotations() const;
    const std::vector<Shot>& shots() const;

    // ---- layout (§17) --------------------------------------------------------
    /// Live move while dragging: forwards to ILayoutEditor::apply under the current scene.
    std::optional<HostRect> apply_layout(const Boundary& target, const RectPx& rect);
    /// End of a move: applies and merges the layout annotation (EG-LR-12).
    LayoutResult commit_layout(const Boundary& target, const RectPx& rect, std::string_view note);
    bool        revert_layout(std::string_view target_id);
    void        revert_all_layouts();
    std::size_t layout_override_count() const;

    // ---- jump (§5.3) ----------------------------------------------------------
    std::vector<JumpTarget> jump_targets() const;
    /// Works while paused and leaves the pause as it is. On success the scene becomes the target's layout.
    bool jump(std::string_view id);

    // ---- submit / outbox -------------------------------------------------------
    SubmitResult submit();
    void retry_outbox();
    bool discard_outbox(const std::string& id);
    const std::vector<OutboxEntry>& outbox() const;

    /// Real time. Receives captures and send results, resends due outbox entries.
    void tick(float real_dt);

    SessionStatus status() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::live_review
