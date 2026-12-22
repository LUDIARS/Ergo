#include "ergo/live_review/stroke.h"

#include <algorithm>
#include <cmath>

#include "ergo/live_review/payload.h"

namespace ergo::live_review {

namespace {

float segment_distance(PointPx p, PointPx a, PointPx b) {
    const float dx = b.x - a.x;
    const float dy = b.y - a.y;
    const float len2 = dx * dx + dy * dy;
    float t = 0.0f;
    if (len2 > 0.0f) {
        t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    const float cx = a.x + t * dx - p.x;
    const float cy = a.y + t * dy - p.y;
    return std::sqrt(cx * cx + cy * cy);
}

/// Iterative RDP (no recursion: a long stroke cannot exhaust the stack).
std::vector<PointPx> rdp(const std::vector<PointPx>& pts, float epsilon) {
    if (pts.size() < 3) return pts;
    std::vector<bool> keep(pts.size(), false);
    keep.front() = true;
    keep.back()  = true;
    std::vector<std::pair<std::size_t, std::size_t>> stack;
    stack.emplace_back(0, pts.size() - 1);
    while (!stack.empty()) {
        const auto [first, last] = stack.back();
        stack.pop_back();
        float       best   = -1.0f;
        std::size_t best_i = first;
        for (std::size_t i = first + 1; i < last; ++i) {
            const float d = segment_distance(pts[i], pts[first], pts[last]);
            if (d > best) {
                best   = d;
                best_i = i;
            }
        }
        if (best > epsilon) {
            keep[best_i] = true;
            stack.emplace_back(first, best_i);
            stack.emplace_back(best_i, last);
        }
    }
    std::vector<PointPx> out;
    for (std::size_t i = 0; i < pts.size(); ++i) {
        if (keep[i]) out.push_back(pts[i]);
    }
    return out;
}

PointPx point_at(const Stroke& s, std::size_t i, const Viewport& vp) {
    return PointPx{static_cast<float>(s[2 * i]) * static_cast<float>(vp.width) / kNormMax,
                   static_cast<float>(s[2 * i + 1]) * static_cast<float>(vp.height) / kNormMax};
}

} // namespace

std::vector<PointPx> simplify_stroke(const std::vector<PointPx>& points, float epsilon_px,
                                     std::size_t max_points) {
    if (max_points < 2) max_points = 2;
    float eps = epsilon_px > 0.0f ? epsilon_px : 0.0f;
    std::vector<PointPx> out = rdp(points, eps);
    while (out.size() > max_points) {
        eps = eps > 0.0f ? eps * 2.0f : 1.0f;
        out = rdp(points, eps);
    }
    return out;
}

int normalize_coord(float value, float extent) {
    if (!(extent > 0.0f) || !std::isfinite(value)) return 0;
    const double v = std::round(static_cast<double>(value) / extent * kNormMax);
    return static_cast<int>(std::clamp(v, 0.0, static_cast<double>(kNormMax)));
}

NormRect normalize_rect(const RectPx& rect, const Viewport& viewport) {
    const float vw = static_cast<float>(viewport.width);
    const float vh = static_cast<float>(viewport.height);
    const int x0 = normalize_coord(std::min(rect.x, rect.x + rect.w), vw);
    const int y0 = normalize_coord(std::min(rect.y, rect.y + rect.h), vh);
    const int x1 = normalize_coord(std::max(rect.x, rect.x + rect.w), vw);
    const int y1 = normalize_coord(std::max(rect.y, rect.y + rect.h), vh);
    NormRect r;
    r.x = std::min(x0, kNormMax - 1);
    r.y = std::min(y0, kNormMax - 1);
    r.w = std::max(1, x1 - r.x);
    r.h = std::max(1, y1 - r.y);
    return r;
}

RectPx denormalize_rect(const NormRect& rect, const Viewport& viewport) {
    const float sx = static_cast<float>(viewport.width) / kNormMax;
    const float sy = static_cast<float>(viewport.height) / kNormMax;
    return RectPx{rect.x * sx, rect.y * sy, rect.w * sx, rect.h * sy};
}

Stroke normalize_stroke(const std::vector<PointPx>& points, const Viewport& viewport) {
    Stroke s;
    s.reserve(points.size() * 2);
    for (const PointPx& p : points) {
        s.push_back(normalize_coord(p.x, static_cast<float>(viewport.width)));
        s.push_back(normalize_coord(p.y, static_cast<float>(viewport.height)));
    }
    return s;
}

float distance_to_stroke(PointPx point, const Stroke& stroke, const Viewport& viewport) {
    const std::size_t n = stroke.size() / 2;
    if (n == 0) return INFINITY;
    if (n == 1) return segment_distance(point, point_at(stroke, 0, viewport), point_at(stroke, 0, viewport));
    float best = INFINITY;
    for (std::size_t i = 0; i + 1 < n; ++i) {
        best = std::min(best, segment_distance(point, point_at(stroke, i, viewport), point_at(stroke, i + 1, viewport)));
    }
    return best;
}

float distance_to_frame(PointPx point, const NormRect& rect, const Viewport& viewport) {
    const RectPx r = denormalize_rect(rect, viewport);
    const PointPx a{r.x, r.y};
    const PointPx b{r.x + r.w, r.y};
    const PointPx c{r.x + r.w, r.y + r.h};
    const PointPx d{r.x, r.y + r.h};
    return std::min({segment_distance(point, a, b), segment_distance(point, b, c),
                     segment_distance(point, c, d), segment_distance(point, d, a)});
}

} // namespace ergo::live_review
