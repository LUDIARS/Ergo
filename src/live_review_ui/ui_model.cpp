/// Equality of the UI model (decides whether the Tela document is declared again, EG-LR-8).
#include "ui_model.h"

namespace ergo::live_review::ui {

namespace {

bool same(const RectPx& a, const RectPx& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }

bool same(const std::vector<PointPx>& a, const std::vector<PointPx>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].x != b[i].x || a[i].y != b[i].y) return false;
    }
    return true;
}

} // namespace

bool Shape::operator==(const Shape& o) const {
    return kind == o.kind && same(rect, o.rect) && same(points, o.points) && color == o.color && width == o.width;
}

bool Item::operator==(const Item& o) const {
    return kind == o.kind && id == o.id && label == o.label && detail == o.detail && selected == o.selected &&
           tone == o.tone && weight == o.weight;
}

bool Model::operator==(const Model& o) const {
    return shown == o.shown && width == o.width && height == o.height && toolbar_x == o.toolbar_x &&
           toolbar_y == o.toolbar_y && toolbar_w == o.toolbar_w && rows == o.rows && shapes == o.shapes &&
           numbers == o.numbers && note == o.note;
}

} // namespace ergo::live_review::ui
