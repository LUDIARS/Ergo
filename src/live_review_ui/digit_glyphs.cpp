/// 3×5 digit glyphs for the shot burner.
#include "digit_glyphs.h"

#include <array>
#include <string>

namespace ergo::live_review::ui {

namespace {

// Rows top → bottom, bit 2 = left column.
constexpr std::array<std::array<unsigned, 5>, 10> kDigits{{
    {7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {7, 1, 7, 4, 7}, {7, 1, 7, 1, 7}, {5, 5, 7, 1, 1},
    {7, 4, 7, 1, 7}, {7, 4, 7, 5, 7}, {7, 1, 1, 1, 1}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 7},
}};

} // namespace

void add_number_glyphs(std::vector<Shape>& shapes, int number, PointPx center, float cell, Rgba color) {
    if (number < 0) return;
    const std::string text = std::to_string(number);
    const float glyph_w = cell * 3.0f;
    const float gap     = cell;
    const float total   = static_cast<float>(text.size()) * glyph_w + static_cast<float>(text.size() - 1) * gap;
    float x = center.x - total * 0.5f;
    const float y = center.y - cell * 2.5f;
    for (const char ch : text) {
        const auto& rows = kDigits[static_cast<std::size_t>(ch - '0')];
        for (std::size_t row = 0; row < rows.size(); ++row) {
            for (unsigned col = 0; col < 3; ++col) {
                if ((rows[row] & (4u >> col)) == 0) continue;
                Shape s;
                s.kind  = Shape::Kind::Fill;
                s.rect  = RectPx{x + static_cast<float>(col) * cell, y + static_cast<float>(row) * cell, cell, cell};
                s.color = color;
                shapes.push_back(s);
            }
        }
        x += glyph_w + gap;
    }
}

} // namespace ergo::live_review::ui
