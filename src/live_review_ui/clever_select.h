#pragma once
/// Clever selection (§6.2): the innermost boundary under the pointer, widened to its parents by the wheel or a
/// click at the same place; a drag (or Shift, or no boundary) makes a free rectangle. Pure logic.

#include <cstddef>
#include <optional>
#include <vector>

#include "ergo/live_review/providers.h"
#include "ergo/live_review/types.h"

namespace ergo::live_review::ui {

/// Pointer travel (px) that turns a press into a drag, and the distance of "the same place".
constexpr float kDragThresholdPx = 4.0f;
/// A free rectangle smaller than this (either side) is ignored.
constexpr float kMinFreeRectPx = 3.0f;

/// A selection waiting for its note: boundaries innermost → outermost, or a free rectangle.
class SelectCandidate {
public:
    static SelectCandidate boundaries(std::vector<Boundary> stack, std::size_t index, PointPx click);
    static SelectCandidate free_rect(const RectPx& rect);

    bool            has_target() const { return !stack_.empty(); }
    const Boundary* target() const;
    RectPx          rect() const;
    std::size_t     index() const { return index_; }
    std::size_t     depth() const { return stack_.size(); }
    PointPx         click() const { return click_; }
    /// Toward the parent (outer) boundary. False at the outermost one or for a free rectangle.
    bool widen();
    /// Back toward the inner boundary.
    bool narrow();

private:
    std::vector<Boundary> stack_;
    std::size_t           index_ = 0;
    RectPx                free_;
    PointPx               click_;
};

bool same_place(PointPx a, PointPx b, float tolerance = kDragThresholdPx);

/// The rectangle spanned by two corners (any order).
RectPx rect_between(PointPx a, PointPx b);

/// The hover index for a new stack: kept when the innermost boundary is the same one, else 0.
std::size_t keep_index(const std::vector<Boundary>& before, std::size_t index, const std::vector<Boundary>& now);

} // namespace ergo::live_review::ui
