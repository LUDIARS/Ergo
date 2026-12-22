#pragma once
/// Shapes → Tela drawings. A Tela drawing holds at most 256 commands and 4096 points (§6.3), so the shapes are
/// split over as many drawings as needed, in order.

#include <vector>

#include <tela/drawing.hpp>

#include "ui_model.h"

namespace ergo::live_review::ui {

constexpr std::size_t kDrawingCommands = 256;
constexpr std::size_t kDrawingPoints   = 4096;

std::vector<::tela::Drawing> to_drawings(const std::vector<Shape>& shapes);

} // namespace ergo::live_review::ui
