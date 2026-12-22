#pragma once
/// Annotations and shots held by the live review core (§1, §6.2, §6.3, §7, §17.3).
/// Coordinates are normalised to the shot's viewport (0..10000 integers).

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "ergo/live_review/types.h"

namespace ergo::live_review {

enum class AnnotationKind { Select, Pen, Layout };

/// The boundary an annotation points at (§7 `target`). `attrs_json` is a JSON object text (2 KiB at most).
struct TargetRef {
    std::string kind;   ///< ui / actor / object / dom
    std::string id;
    std::string path;
    std::string label;
    std::string attrs_json = "{}";
};

/// The `host` member of a layout annotation: before / after in the app's own coordinates (§17.2).
struct HostLayout {
    std::string unit = "px";
    HostRect    from;
    HostRect    to;
};

/// One stroke: x0, y0, x1, y1, … normalised integers (2..512 points).
using Stroke = std::vector<int>;

struct Annotation {
    std::uint32_t             serial  = 0;  ///< session-local id (stable while the annotation lives)
    std::uint32_t             shot    = 0;  ///< serial of the shot it belongs to
    AnnotationKind            kind    = AnnotationKind::Select;
    std::string               note;
    std::optional<NormRect>   rect;         ///< select (required), layout (before)
    std::optional<NormRect>   to_rect;      ///< layout (after)
    std::optional<TargetRef>  target;       ///< select (optional), layout (required)
    std::vector<Stroke>       strokes;      ///< pen
    std::optional<HostLayout> host;         ///< layout (optional)
    std::string               scene_key;    ///< layout: the scene of the override (§17.2)
};

/// An encoded shot image (§7 `image`).
struct ShotImage {
    std::string content_type;  ///< image/jpeg / image/png / image/webp
    Bytes       data;
};

/// The context of the screen when annotations were made (§1 shot, §7 `shots[]`).
struct Shot {
    std::uint32_t            serial      = 0;
    SceneRef                 scene;
    Viewport                 viewport;
    std::uint64_t            frame       = 0;
    double                   world_time  = 0.0;
    bool                     paused      = false;
    bool                     layout_shot = false;  ///< the shared "layout shot" (§6.3)
    std::optional<Image>     frame_image;          ///< captured frame (top-down, long side ≤ 1280 px)
    std::optional<ShotImage> image;                ///< encoded at submit time
};

} // namespace ergo::live_review
