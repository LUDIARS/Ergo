/// IBoundaryProvider over an ergo_ui_kit tree (§5.2): the nodes under the point, innermost first.
#include <utility>

#include "ergo/live_review/ui_kit_provider.h"
#include "ui_kit_nodes.h"

namespace ergo::live_review {

UiKitBoundaries::UiKitBoundaries(const ui_kit::UIContext& context, UiKitOptions options)
    : context_(context), options_(std::move(options)) {}

std::vector<Boundary> UiKitBoundaries::hit(PointPx point) const {
    const float scale = options_.scale > 0.0f ? options_.scale : 1.0f;
    const auto& root  = context_.document().root;
    std::vector<Boundary> out;
    for (const ui_kit::Node* n : detail::ui_kit_nodes_at(root, point.x * scale, point.y * scale)) {
        out.push_back(detail::ui_kit_boundary(root, *n, options_));
    }
    return out;
}

} // namespace ergo::live_review
