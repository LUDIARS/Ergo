#pragma once
/// The shapes of one annotation (§6.2, §17.2): selection frame, pen strokes, layout before (dashed) / after
/// (solid) with an arrow, and a numbered badge. Shared by the redline UI and the shot burner (§6.3).

#include <optional>
#include <vector>

#include "ergo/live_review/annotation.h"
#include "ergo/live_review/types.h"
#include "ui_model.h"

namespace ergo::live_review::ui {

struct MarkStyle {
    Rgba  color{230, 40, 40, 255};
    Rgba  layout_color{240, 150, 30, 255};
    float line  = 2.0f;   ///< px
    float badge = 18.0f;  ///< badge diameter, px
};

/// Appends the shapes of annotation `number` (1-based; 0 = no badge) in viewport px of `viewport`.
void add_mark_shapes(std::vector<Shape>& shapes, std::vector<NumberLabel>& numbers, int number, AnnotationKind kind,
                     const std::optional<NormRect>& rect, const std::optional<NormRect>& to_rect,
                     const std::vector<Stroke>& strokes, const Viewport& viewport, const MarkStyle& style);

/// A rectangle outline as shapes (solid or dashed).
Shape frame_shape(const RectPx& rect, Rgba color, float width, bool dashed = false);

/// A line from `a` to `b` with a two-stroke arrow head at `b`.
void add_arrow(std::vector<Shape>& shapes, PointPx a, PointPx b, Rgba color, float width);

} // namespace ergo::live_review::ui
