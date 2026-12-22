#pragma once
/// The C++ side of the C bridge for Web (Emscripten) hosts (§5.4). The host builds a Bridge from its
/// providers and installs it; the browser library calls the extern "C" functions in c_bridge.h. The UI and
/// the sending live in the browser; the bridge only exposes the app.

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ergo/live_review/providers.h"
#include "ergo/live_review/types.h"

namespace ergo::live_review {

/// Where the app's design viewport sits in the canvas, in CSS px (canvas top-left = origin).
struct CssViewport {
    float left   = 0.0f;
    float top    = 0.0f;
    float width  = 0.0f;
    float height = 0.0f;
};

/// Input capture requested by the browser library (§5.4). All = every game input stops (IInputGate).
enum class InputCapture : std::int32_t { None = 0, Pointer = 1, All = 2 };

struct BridgeDeps {
    IPauseSource*                         pause      = nullptr;  ///< default: world_time_pause()
    IInputGate*                           input_gate = nullptr;
    IFrameCapture*                        capture    = nullptr;
    ILayoutEditor*                        layout     = nullptr;
    IJumpProvider*                        jump       = nullptr;
    std::vector<const IBoundaryProvider*> boundaries;
};

class Bridge {
public:
    explicit Bridge(BridgeDeps deps);
    /// Releases the pause requests handed out through the bridge and lifts the input block.
    ~Bridge();

    Bridge(const Bridge&)            = delete;
    Bridge& operator=(const Bridge&) = delete;

    void set_scene(const SceneRef& scene);
    /// `app` = the design viewport in app px, `css` = where it is drawn in the canvas.
    void set_viewport(const Viewport& app, const CssViewport& css);

    std::uint32_t acquire_pause(std::string_view reason);
    void          release_pause(std::uint32_t token);  ///< only tokens this bridge handed out
    bool          is_paused() const;

    void         set_input_capture(InputCapture mode);
    InputCapture input_capture() const;

    std::string state_json() const;
    std::string jump_targets_json() const;
    bool        jump(std::string_view id);
    /// Boundaries under a CSS point, innermost first, rects in CSS px.
    std::string boundaries_json(float css_x, float css_y);
    std::string scene_json() const;
    std::string viewport_json() const;

    bool capture_request();
    /// 1 = ready (size written), 0 = pending, -1 = none / failed / not requested.
    int  capture_poll(std::int32_t* width, std::int32_t* height);
    /// Copies the ready image (RGBA8, top-down). Returns the byte size; copies only when it fits, then
    /// forgets the image. -1 when no image is ready.
    std::int32_t capture_copy(std::uint8_t* buffer, std::int32_t capacity);

    bool layout_editable(std::string_view target_id) const;
    /// CSS rect in, the app's own rect out as JSON {"unit","x","y","w","h"}; empty = refused / unavailable.
    std::optional<std::string> layout_apply(std::string_view target_id, float x, float y, float w, float h);
    void layout_revert(std::string_view target_id);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

/// The bridge the C functions use. nullptr uninstalls. The host keeps ownership.
void install_bridge(Bridge* bridge);
Bridge* installed_bridge();

/// Writes `json` plus a NUL into `buffer` when it fits and returns its length without the NUL. When it does
/// not fit, writes an empty string (if capacity > 0) and still returns the length: call again with
/// length + 1 bytes.
std::int32_t write_json_to_buffer(const std::string& json, char* buffer, std::int32_t capacity);

} // namespace ergo::live_review
