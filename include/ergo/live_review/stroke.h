#pragma once
/// Stroke simplification and viewport normalisation (§6.3), and the eraser's hit test (§6.2).

#include <cstddef>
#include <vector>

#include "ergo/live_review/annotation.h"
#include "ergo/live_review/types.h"

namespace ergo::live_review {

/// Ramer–Douglas–Peucker with `epsilon_px`. When the result still has more than `max_points`, the
/// tolerance is doubled until it fits. Keeps the first and last point.
std::vector<PointPx> simplify_stroke(const std::vector<PointPx>& points,
                                     float epsilon_px = 1.5f,
                                     std::size_t max_points = 512);

/// `value` / `extent` as 0..10000 (clamped). 0 when the extent is not positive.
int normalize_coord(float value, float extent);

/// The rect as 0..10000 integers with w, h ≥ 1 and x + w ≤ 10000, y + h ≤ 10000.
NormRect normalize_rect(const RectPx& rect, const Viewport& viewport);

/// Back to viewport px.
RectPx denormalize_rect(const NormRect& rect, const Viewport& viewport);

/// The points as x0, y0, x1, y1, … normalised integers.
Stroke normalize_stroke(const std::vector<PointPx>& points, const Viewport& viewport);

/// Shortest distance in viewport px from `point` to the polyline.
float distance_to_stroke(PointPx point, const Stroke& stroke, const Viewport& viewport);

/// Shortest distance in viewport px from `point` to the rect's outline (the frame, not its inside).
float distance_to_frame(PointPx point, const NormRect& rect, const Viewport& viewport);

} // namespace ergo::live_review
