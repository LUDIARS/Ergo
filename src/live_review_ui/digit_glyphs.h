#pragma once
/// Badge numbers for burnt-in shots (§6.3): a 3×5 cell digit font drawn with filled rectangles, so the shot
/// burner needs no font file.

#include <vector>

#include "ergo/live_review/types.h"
#include "ui_model.h"

namespace ergo::live_review::ui {

/// Appends the digits of `number` centred on `center`, each cell `cell` px.
void add_number_glyphs(std::vector<Shape>& shapes, int number, PointPx center, float cell, Rgba color);

} // namespace ergo::live_review::ui
