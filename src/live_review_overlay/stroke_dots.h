#pragma once
/// The stroke being drawn as round dots for Pictor's quad pipeline (private to ergo_live_review_overlay).
/// EG-LR-8: the overlay draws ReviewUi::live_stroke() itself, outside the Tela frame, so a moving pen does
/// not re-plan the UI.

#include <cstddef>
#include <vector>

#include "ergo/live_review/review_ui.h"

namespace ergo::live_review::detail {

/// One filled circle: centre and diameter in physical px, colour 0..1.
struct StrokeDot {
    float x    = 0.0f;
    float y    = 0.0f;
    float size = 0.0f;
    float r    = 1.0f;
    float g    = 1.0f;
    float b    = 1.0f;
    float a    = 1.0f;
};

/// Dots along the polyline, at most a third of the width apart so they read as a line. `dpi_scale` turns
/// logical px into physical px. Empty for an empty stroke; at most `max_dots` (the tail is dropped).
std::vector<StrokeDot> stroke_dots(const LiveStroke& stroke, float dpi_scale, std::size_t max_dots = 16384);

} // namespace ergo::live_review::detail
