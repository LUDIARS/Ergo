#pragma once
/// Value types shared by the live review core and its companions (spec/feature/module/live_review.md §5.2).
/// Pure C++17, no graphics / window / Tela / curl dependency (EG-LR-7).

#include <cstdint>
#include <string>
#include <vector>

namespace ergo::live_review {

/// A point in viewport logical px (origin = top-left of the app's design viewport, §6.3).
struct PointPx {
    float x = 0.0f;
    float y = 0.0f;
};

/// A rectangle in viewport logical px.
struct RectPx {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

/// A rectangle in the app's own coordinate system (`unit` names it, e.g. "px"). §17.2
struct HostRect {
    std::string unit = "px";
    double      x    = 0.0;
    double      y    = 0.0;
    double      w    = 0.0;
    double      h    = 0.0;
};

/// A rectangle normalised to the viewport: integers 0..10000 (§6.3, §7 `rect`).
struct NormRect {
    int x = 0;
    int y = 0;
    int w = 0;
    int h = 0;
};

inline bool operator==(const NormRect& a, const NormRect& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
inline bool operator!=(const NormRect& a, const NormRect& b) { return !(a == b); }

/// The app's design viewport (logical px, without letterbox) and its device scale (§6.3).
struct Viewport {
    int   width     = 0;
    int   height    = 0;
    float dpi_scale = 1.0f;
};

/// The scene the app shows now (`set_scene`, §5.2). All three are optional.
struct SceneRef {
    std::string layout_id;
    std::string frame_id;
    std::string name;
};

using Bytes = std::vector<std::uint8_t>;

/// An RGBA8 frame without the overlay (§5.2 IFrameCapture). `bottom_up` = rows stored bottom row first
/// (glReadPixels); the core and the C bridge turn such images top-down.
struct Image {
    int   width     = 0;
    int   height    = 0;
    Bytes rgba;
    bool  bottom_up = false;
};

} // namespace ergo::live_review
