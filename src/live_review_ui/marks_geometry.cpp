/// Shapes of an annotation (§6.2, §17.2).
#include "marks_geometry.h"

#include <algorithm>
#include <cmath>

#include "ergo/live_review/stroke.h"

namespace ergo::live_review::ui {

namespace {

PointPx stroke_point(const Stroke& s, std::size_t i, const Viewport& vp) {
    return PointPx{static_cast<float>(s[i * 2]) * static_cast<float>(vp.width) / 10000.0f,
                   static_cast<float>(s[i * 2 + 1]) * static_cast<float>(vp.height) / 10000.0f};
}

PointPx center(const RectPx& r) { return PointPx{r.x + r.w * 0.5f, r.y + r.h * 0.5f}; }

void add_badge(std::vector<Shape>& shapes, std::vector<NumberLabel>& numbers, int number, PointPx at,
               const Viewport& vp, const MarkStyle& style) {
    if (number <= 0) return;
    const float d = style.badge;
    // Keep the whole badge inside the viewport.
    const float cx = std::clamp(at.x, d * 0.5f, std::max(d * 0.5f, static_cast<float>(vp.width) - d * 0.5f));
    const float cy = std::clamp(at.y, d * 0.5f, std::max(d * 0.5f, static_cast<float>(vp.height) - d * 0.5f));
    Shape badge;
    badge.kind  = Shape::Kind::Badge;
    badge.rect  = RectPx{cx - d * 0.5f, cy - d * 0.5f, d, d};
    badge.color = style.color;
    shapes.push_back(badge);
    numbers.push_back(NumberLabel{number, cx, cy});
}

} // namespace

Shape frame_shape(const RectPx& rect, Rgba color, float width, bool dashed) {
    Shape s;
    s.kind  = dashed ? Shape::Kind::DashedFrame : Shape::Kind::Frame;
    s.rect  = rect;
    s.color = color;
    s.width = width;
    return s;
}

void add_arrow(std::vector<Shape>& shapes, PointPx a, PointPx b, Rgba color, float width) {
    const float dx  = b.x - a.x;
    const float dy  = b.y - a.y;
    const float len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 1.0f)) return;
    Shape line;
    line.kind   = Shape::Kind::Line;
    line.points = {a, b};
    line.color  = color;
    line.width  = width;
    shapes.push_back(line);
    const float head = std::min(10.0f, len * 0.4f);
    const float ux = dx / len;
    const float uy = dy / len;
    for (const float side : {1.0f, -1.0f}) {
        // 30 degrees off the shaft, pointing back.
        const float hx = -ux * 0.866f - side * uy * 0.5f;
        const float hy = -uy * 0.866f + side * ux * 0.5f;
        Shape wing  = line;
        wing.points = {b, PointPx{b.x + hx * head, b.y + hy * head}};
        shapes.push_back(wing);
    }
}

void add_mark_shapes(std::vector<Shape>& shapes, std::vector<NumberLabel>& numbers, int number, AnnotationKind kind,
                     const std::optional<NormRect>& rect, const std::optional<NormRect>& to_rect,
                     const std::vector<Stroke>& strokes, const Viewport& viewport, const MarkStyle& style) {
    switch (kind) {
        case AnnotationKind::Select: {
            if (!rect) return;
            const RectPx r = denormalize_rect(*rect, viewport);
            shapes.push_back(frame_shape(r, style.color, style.line));
            add_badge(shapes, numbers, number, PointPx{r.x, r.y}, viewport, style);
            return;
        }
        case AnnotationKind::Pen: {
            for (const Stroke& s : strokes) {
                const std::size_t n = s.size() / 2;
                if (n < 2) continue;
                Shape line;
                line.kind  = Shape::Kind::Polyline;
                line.color = style.color;
                line.width = style.line;
                for (std::size_t i = 0; i < n; ++i) line.points.push_back(stroke_point(s, i, viewport));
                shapes.push_back(std::move(line));
            }
            if (!strokes.empty() && strokes.front().size() >= 2) {
                add_badge(shapes, numbers, number, stroke_point(strokes.front(), 0, viewport), viewport, style);
            }
            return;
        }
        case AnnotationKind::Layout: {
            if (!rect || !to_rect) return;
            const RectPx from = denormalize_rect(*rect, viewport);
            const RectPx to   = denormalize_rect(*to_rect, viewport);
            shapes.push_back(frame_shape(from, style.layout_color, style.line, true));
            shapes.push_back(frame_shape(to, style.layout_color, style.line));
            add_arrow(shapes, center(from), center(to), style.layout_color, style.line);
            add_badge(shapes, numbers, number, PointPx{to.x, to.y}, viewport, style);
            return;
        }
    }
}

} // namespace ergo::live_review::ui
