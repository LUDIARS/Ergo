#pragma once
/// What the host hands to the live review (§5.2). Every provider is optional: a missing one disables the
/// matching feature and the status says why.

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ergo/live_review/annotation.h"
#include "ergo/live_review/types.h"

namespace ergo::live_review {

/// A rectangle the select tool snaps to (§1 boundary). `attrs_json` is a JSON object text, 2 KiB at most.
struct Boundary {
    std::string             kind;   ///< ui / actor / object
    std::string             id;
    std::string             path;
    std::string             label;
    RectPx                  rect;
    std::optional<Vec3>     world_position;
    std::string             attrs_json = "{}";
    std::optional<HostRect> host_rect;  ///< the same rect in the app's own coordinates (§17.2, optional)
};

/// Boundaries under a point, innermost first.
class IBoundaryProvider {
public:
    virtual ~IBoundaryProvider() = default;
    virtual std::vector<Boundary> hit(PointPx point) const = 0;
};

struct JumpTarget {
    std::string id;
    std::string label;
    std::string layout_id;
};

class IJumpProvider {
public:
    virtual ~IJumpProvider() = default;
    virtual std::vector<JumpTarget> targets() const = 0;
    virtual bool jump(std::string_view id) = 0;
};

/// Reads one frame without the overlay. `done` may be called from any thread; std::nullopt = failed.
class IFrameCapture {
public:
    virtual ~IFrameCapture() = default;
    virtual void request(std::function<void(std::optional<Image>)> done) = 0;
};

/// One annotation drawn into a shot image (number, frame, strokes, layout before / after). Normalised.
struct ShotMark {
    int                     number = 0;  ///< 1-based number shown in the list
    AnnotationKind          kind   = AnnotationKind::Select;
    std::optional<NormRect> rect;
    std::optional<NormRect> to_rect;
    std::vector<Stroke>     strokes;
};

struct ShotMarks {
    std::vector<ShotMark> marks;
};

/// Burns the marks into the image and encodes it (JPEG quality 80 in `_ui`). Empty = could not encode.
class IShotEncoder {
public:
    virtual ~IShotEncoder() = default;
    virtual std::optional<Bytes> encode(const Image& image, const ShotMarks& marks) = 0;
};

/// true = stop every input to the game (§5.5). Called on the main thread.
class IInputGate {
public:
    virtual ~IInputGate() = default;
    virtual void set_blocked(bool blocked) = 0;
};

/// In-process layout override (§17). `apply` shows the rect at once and returns it in the app's own
/// coordinates; std::nullopt = refused. `revert` drops the override of that target.
class ILayoutEditor {
public:
    virtual ~ILayoutEditor() = default;
    virtual bool editable(const Boundary& boundary) const = 0;
    virtual std::optional<HostRect> apply(std::string_view target_id, RectPx rect) = 0;
    virtual void revert(std::string_view target_id) = 0;
};

/// Source of world-time pause requests. The default is ergo_world_time (make_world_time_pause()).
/// `acquire` returning 0 means "this app cannot pause" (the disabled world_time build).
class IPauseSource {
public:
    virtual ~IPauseSource() = default;
    virtual std::uint32_t acquire(std::string_view reason) = 0;
    virtual void          release(std::uint32_t token) = 0;
    virtual bool          is_paused() const = 0;
    virtual std::size_t   pause_count() const = 0;
    virtual double        world_time_seconds() const = 0;
};

/// The pause source over ergo::world_time::Engine::instance().
IPauseSource& world_time_pause();

} // namespace ergo::live_review
