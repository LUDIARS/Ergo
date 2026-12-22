/// Clever selection (§6.2).
#include "clever_select.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ergo::live_review::ui {

SelectCandidate SelectCandidate::boundaries(std::vector<Boundary> stack, std::size_t index, PointPx click) {
    SelectCandidate c;
    c.stack_ = std::move(stack);
    c.index_ = c.stack_.empty() ? 0 : std::min(index, c.stack_.size() - 1);
    c.click_ = click;
    return c;
}

SelectCandidate SelectCandidate::free_rect(const RectPx& rect) {
    SelectCandidate c;
    c.free_  = rect;
    c.click_ = PointPx{rect.x, rect.y};
    return c;
}

const Boundary* SelectCandidate::target() const { return stack_.empty() ? nullptr : &stack_[index_]; }

RectPx SelectCandidate::rect() const { return stack_.empty() ? free_ : stack_[index_].rect; }

bool SelectCandidate::widen() {
    if (index_ + 1 >= stack_.size()) return false;
    ++index_;
    return true;
}

bool SelectCandidate::narrow() {
    if (index_ == 0) return false;
    --index_;
    return true;
}

bool same_place(PointPx a, PointPx b, float tolerance) {
    return std::fabs(a.x - b.x) <= tolerance && std::fabs(a.y - b.y) <= tolerance;
}

RectPx rect_between(PointPx a, PointPx b) {
    const float x0 = std::min(a.x, b.x);
    const float y0 = std::min(a.y, b.y);
    return RectPx{x0, y0, std::fabs(a.x - b.x), std::fabs(a.y - b.y)};
}

std::size_t keep_index(const std::vector<Boundary>& before, std::size_t index, const std::vector<Boundary>& now) {
    if (before.empty() || now.empty() || before.front().id != now.front().id) return 0;
    return std::min(index, now.size() - 1);
}

} // namespace ergo::live_review::ui
