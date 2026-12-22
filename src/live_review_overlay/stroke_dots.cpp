/// The stroke being drawn as round dots (EG-LR-8).
#include "stroke_dots.h"

#include <algorithm>
#include <cmath>

namespace ergo::live_review::detail {

std::vector<StrokeDot> stroke_dots(const LiveStroke& stroke, float dpi_scale, std::size_t max_dots) {
    std::vector<StrokeDot> out;
    if (stroke.points.empty() || max_dots == 0) return out;
    const float scale = dpi_scale > 0.0f ? dpi_scale : 1.0f;
    const float size  = std::max(1.0f, stroke.width * scale);
    const float step  = std::max(0.5f, size / 3.0f);
    StrokeDot   dot;
    dot.size = size;
    dot.r    = stroke.r / 255.0f;
    dot.g    = stroke.g / 255.0f;
    dot.b    = stroke.b / 255.0f;
    dot.a    = stroke.a / 255.0f;

    auto push = [&](float x, float y) {
        if (out.size() >= max_dots) return false;
        dot.x = x;
        dot.y = y;
        out.push_back(dot);
        return true;
    };
    const PointPx& first = stroke.points.front();
    if (!push(first.x * scale, first.y * scale)) return out;
    for (std::size_t i = 1; i < stroke.points.size(); ++i) {
        const float ax = stroke.points[i - 1].x * scale;
        const float ay = stroke.points[i - 1].y * scale;
        const float bx = stroke.points[i].x * scale;
        const float by = stroke.points[i].y * scale;
        const float length = std::hypot(bx - ax, by - ay);
        const int   steps  = std::max(1, static_cast<int>(std::ceil(length / step)));
        for (int s = 1; s <= steps; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(steps);
            if (!push(ax + (bx - ax) * t, ay + (by - ay) * t)) return out;
        }
    }
    return out;
}

} // namespace ergo::live_review::detail
