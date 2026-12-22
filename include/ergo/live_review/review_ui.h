#pragma once
/// ergo_live_review_ui: the toolbar and the redline tools over a Session (§5.2, §6, §17.2).
///
/// ReviewUi owns the Session and a Tela runtime (hidden: this header is C++17 and shows no Tela type). It
/// declares the UI, takes the host's input first and has no drawing API: `_surface` (CPU) and `_overlay` (GPU)
/// draw it. The host passes every event here first and forwards to the app only what returns false.
///
/// EG-LR-4  in redline mode on_pointer / on_key / on_text always return true. Otherwise only a pointer on the
///          toolbar returns true; keys and text return false.
/// EG-LR-8  revision() moves on every change of what the UI shows (the caret blink included); the stroke being
///          drawn is not part of it: the host draws live_stroke() itself.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ergo/live_review/config.h"
#include "ergo/live_review/session.h"
#include "ergo/live_review/types.h"
#include "ergo/live_review/ui_events.h"

namespace ergo::live_review {

/// Redline tools (§6.2). Layout exists only when the host gave an ILayoutEditor (§17.2).
enum class Tool { Select, Pen, Eraser, Layout };

/// Where the toolbar sticks to the viewport edge (§6.1, default top-right).
enum class Dock { TopLeft, TopCenter, TopRight, Left, Right, BottomLeft, BottomCenter, BottomRight };

/// The stroke being drawn, for the host to draw with its own renderer (EG-LR-8). Empty points = none.
struct LiveStroke {
    std::vector<PointPx> points;
    std::uint8_t         r     = 230;
    std::uint8_t         g     = 40;
    std::uint8_t         b     = 40;
    std::uint8_t         a     = 255;
    float                width = 3.0f;  ///< logical px
};

struct UiOptions {
    Dock  dock             = Dock::TopRight;
    float eraser_radius_px = 8.0f;
    float toolbar_width    = 280.0f;  ///< logical px
};

class ReviewUi {
public:
    /// When `deps.encoder` is null the UI supplies its JPEG encoder (make_jpeg_shot_encoder, §6.3).
    ReviewUi(Config config, SessionDeps deps, UiOptions options = {});
    ~ReviewUi();

    ReviewUi(const ReviewUi&)            = delete;
    ReviewUi& operator=(const ReviewUi&) = delete;

    Session&       session();
    const Session& session() const;

    // ---- host input (§5.2) ---------------------------------------------------
    void set_viewport(const Viewport& viewport);
    bool on_pointer(const PointerEvent& event);
    bool on_key(const KeyEvent& event);
    bool on_text(std::string_view utf8);
    /// Real time: the session's tick (send results, captures) and the caret blink.
    void tick(float real_dt);

    // ---- state ----------------------------------------------------------------
    Tool tool() const;
    void set_tool(Tool tool);
    bool tool_available(Tool tool) const;
    void set_dock(Dock dock);
    Dock dock() const;
    void set_collapsed(bool collapsed);
    bool collapsed() const;

    /// The note editor of the selection / pen group / annotation being written (§6.2).
    bool               note_open() const;
    const std::string& note_text() const;

    /// The last one-line message (why a tool did nothing, a submit result, …). Empty = none.
    const std::string& message() const;

    /// False after hide(): the UI is not drawn and takes no input (every on_* returns false).
    bool               shown() const;
    void               hide(std::string reason);
    const std::string& hidden_reason() const;

    /// Moves on every change of what the UI shows (EG-LR-8).
    std::uint64_t revision() const;
    LiveStroke    live_stroke() const;

    /// Bounds of a declared element by its stable id (e.g. "lr.pause", "lr.redline", "lr.submit"), viewport px.
    std::optional<RectPx>    element_rect(std::string_view id) const;
    std::vector<std::string> element_ids() const;
    /// True when the point lies on the UI's own panels (the toolbar's exclusive area).
    bool over_ui(PointPx point) const;

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
    friend Impl& review_ui_impl(ReviewUi& ui);
    friend const Impl& review_ui_impl(const ReviewUi& ui);
};

} // namespace ergo::live_review
