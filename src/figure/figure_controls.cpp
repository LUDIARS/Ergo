#include "ergo/figure/figure_controls.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ergo::figure {
namespace {

float weight_of(const FigureWeights& w, const std::string& name) {
    const auto it = w.find(name);
    return it != w.end() && std::isfinite(it->second) ? it->second : 0.0f;
}

/// 折れ線。 両端の外は端の値。
float bend(const std::vector<std::array<float, 2>>& curve, float x) {
    if (curve.empty()) return x;
    if (x <= curve.front()[0]) return curve.front()[1];
    for (std::size_t i = 1; i < curve.size(); ++i) {
        const auto &a = curve[i - 1], &b = curve[i];
        if (x <= b[0]) return b[0] > a[0] ? a[1] + (b[1] - a[1]) * (x - a[0]) / (b[0] - a[0]) : b[1];
    }
    return curve.back()[1];
}

void add(const Figure& f, const std::vector<FigureTarget>& targets, std::uint32_t at, float weight, const std::vector<std::uint8_t*>& blocks) {
    for (const FigureTarget& t : targets)
        for (const std::uint32_t o : t.offsets) {
            float step, now;
            std::memcpy(&step, f.bin.data() + at, 4);
            at += 4;
            if (t.draw >= blocks.size() || !blocks[t.draw]) continue;
            std::memcpy(&now, blocks[t.draw] + o, 4);
            now += step * weight;
            std::memcpy(blocks[t.draw] + o, &now, 4);
        }
}

}  // namespace

std::vector<std::string> control_names(const Figure& figure) {
    std::vector<std::string> out;
    const auto once = [&](const std::string& n) { if (std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n); };
    for (const FigureControl& c : figure.controls) once(c.name);
    for (const FigureShapes& s : figure.shapes) for (const FigureShapeKey& k : s.keys) once(k.name);
    return out;
}

std::vector<FigureShapeMix> shape_mix(const FigureShapes& shapes, const FigureWeights& weights) {
    std::vector<std::string> names;
    float total = 0;
    for (const FigureShapeKey& k : shapes.keys) {
        if (std::find(names.begin(), names.end(), k.name) != names.end()) continue;
        names.push_back(k.name);
        total += std::max(0.0f, weight_of(weights, k.name));
    }
    std::vector<FigureShapeMix> out;
    if (!(total > 0) || total < shapes.from) return out;
    const float open = std::min(total, 1.0f);
    for (const std::string& name : names) {
        const float share = std::max(0.0f, weight_of(weights, name)) / total;
        if (!(share > 0)) continue;
        // 今の開きをはさむ 2 枚。 端の外は端の画
        int below = -1, above = -1;
        for (int i = 0; i < static_cast<int>(shapes.keys.size()); ++i) {
            const FigureShapeKey& k = shapes.keys[i];
            if (k.name != name) continue;
            if (k.open <= open && (below < 0 || k.open > shapes.keys[below].open)) below = i;
            if (k.open >= open && (above < 0 || k.open < shapes.keys[above].open)) above = i;
        }
        if (below < 0) below = above;
        if (above < 0) above = below;
        const float a = shapes.keys[below].open, b = shapes.keys[above].open, t = b > a ? (open - a) / (b - a) : 0.0f;
        if (t < 1) out.push_back({static_cast<std::uint32_t>(below), share * (1 - t)});
        if (t > 0) out.push_back({static_cast<std::uint32_t>(above), share * t});
    }
    return out;
}

void apply_controls(const Figure& figure, const FigureWeights& weights, const std::vector<std::uint8_t*>& blocks) {
    if (weights.empty()) return;
    for (const FigureControl& c : figure.controls) {
        const float v = bend(c.curve, std::clamp(weight_of(weights, c.name), c.low, c.high));
        if (v != 0) add(figure, c.targets, c.offset, v, blocks);
    }
    for (const FigureShapes& s : figure.shapes)
        for (const FigureShapeMix& m : shape_mix(s, weights)) add(figure, s.targets, s.keys[m.key].values_offset, m.weight, blocks);
}

void blend_shapes(const Figure& figure, const FigureShapes& shapes, const std::vector<FigureShapeMix>& mix, std::vector<std::uint8_t>& out) {
    out.resize(shapes.bytes());
    if (mix.empty()) {
        const FigureImage& image = figure.images[shapes.image];
        std::uint8_t* to = out.data();
        for (const FigureRect& r : shapes.rects)
            for (std::uint32_t y = 0; y < r.height; ++y, to += std::size_t(r.width) * 4)
                std::memcpy(to, figure.bin.data() + image.offset + (std::size_t(r.y + y) * image.width + r.x) * 4, std::size_t(r.width) * 4);
        return;
    }
    if (mix.size() == 1) {
        std::memcpy(out.data(), figure.bin.data() + shapes.keys[mix[0].key].pixels_offset, out.size());
        return;
    }
    std::vector<std::uint32_t> sum(out.size(), 1u << 15);  // 16 bit の固定小数
    std::uint32_t left = 1u << 16;
    for (std::size_t i = 0; i < mix.size(); ++i) {
        const std::uint32_t w = i + 1 == mix.size() ? left : std::min(left, static_cast<std::uint32_t>(std::lround(mix[i].weight * 65536.0f)));
        left -= w;
        const std::uint8_t* from = figure.bin.data() + shapes.keys[mix[i].key].pixels_offset;
        for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += from[k] * w;
    }
    for (std::size_t k = 0; k < sum.size(); ++k) out[k] = static_cast<std::uint8_t>(sum[k] >> 16);
}

}  // namespace ergo::figure
