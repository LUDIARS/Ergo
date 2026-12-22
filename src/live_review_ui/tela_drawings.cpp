/// Shapes → Tela drawings, split by Tela's per-drawing budget.
#include "tela_drawings.h"

namespace ergo::live_review::ui {

namespace {

::tela::Color color_of(Rgba c) { return ::tela::Color{c.r, c.g, c.b, c.a}; }

::tela::Rect rect_of(const RectPx& r) { return ::tela::Rect{r.x, r.y, r.w, r.h}; }

std::size_t points_of(const Shape& s) {
    switch (s.kind) {
        case Shape::Kind::DashedFrame: return 5;
        case Shape::Kind::Polyline: return s.points.size();
        case Shape::Kind::Line: return 2;
        default: return 0;
    }
}

void append(::tela::Drawing& d, const Shape& s) {
    const ::tela::Color color = color_of(s.color);
    const ::tela::Stroke stroke{color, s.width};
    switch (s.kind) {
        case Shape::Kind::Frame:
            d.rectangle(rect_of(s.rect), ::tela::Color{0, 0, 0, 0}, stroke);
            break;
        case Shape::Kind::DashedFrame: {
            const auto& r = s.rect;
            ::tela::Stroke dashed = stroke;
            dashed.dash = 6.0f;
            dashed.gap  = 4.0f;
            d.polyline({{r.x, r.y}, {r.x + r.w, r.y}, {r.x + r.w, r.y + r.h}, {r.x, r.y + r.h}, {r.x, r.y}}, dashed);
            break;
        }
        case Shape::Kind::Polyline: {
            std::vector<::tela::Point> pts;
            pts.reserve(s.points.size());
            for (const auto& p : s.points) pts.push_back(::tela::Point{p.x, p.y});
            d.polyline(std::move(pts), stroke);
            break;
        }
        case Shape::Kind::Line:
            if (s.points.size() >= 2) {
                d.line({s.points[0].x, s.points[0].y}, {s.points[1].x, s.points[1].y}, stroke);
            }
            break;
        case Shape::Kind::Badge:
            d.ellipse(rect_of(s.rect), color, ::tela::Stroke{::tela::Color{255, 255, 255, 255}, 1.5f});
            break;
        case Shape::Kind::Handle:
            d.rectangle(rect_of(s.rect), ::tela::Color{255, 255, 255, 255}, ::tela::Stroke{color, 1.0f});
            break;
        case Shape::Kind::Fill:
            d.rectangle(rect_of(s.rect), color, ::tela::Stroke{::tela::Color{0, 0, 0, 0}, 0.0f});
            break;
    }
}

} // namespace

std::vector<::tela::Drawing> to_drawings(const std::vector<Shape>& shapes) {
    std::vector<::tela::Drawing> out;
    std::size_t commands = 0;
    std::size_t points   = 0;
    for (const Shape& s : shapes) {
        const std::size_t need = points_of(s);
        if (need > kDrawingPoints) continue;  // never: strokes are 512 points at most
        if (out.empty() || commands + 1 > kDrawingCommands || points + need > kDrawingPoints) {
            out.emplace_back();
            commands = 0;
            points   = 0;
        }
        append(out.back(), s);
        ++commands;
        points += need;
    }
    return out;
}

} // namespace ergo::live_review::ui
