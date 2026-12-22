// ergo_ui_kit — rectangle overrides applied after the layout (live review trial placement,
// spec/module/ui_kit.md "矩形の上書き").
#include "ergo/ui_kit/ui_kit.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace ergo::ui_kit {

namespace {

std::size_t path_depth(const std::string& resolved_path) {
    return static_cast<std::size_t>(std::count(resolved_path.begin(), resolved_path.end(), '/'));
}

std::string parent_of(const std::string& resolved_path) {
    const std::size_t slash = resolved_path.rfind('/');
    return slash == std::string::npos ? std::string{} : resolved_path.substr(0, slash);
}

struct Pending {
    Node*       node  = nullptr;
    Rect        rect;
    std::size_t depth = 0;
    std::size_t order = 0;
};

} // namespace

void UIContext::set_rect_override(const std::string& path, const Rect& rect) {
    for (auto& o : rect_overrides_) {
        if (o.path == path) {
            o.rect = rect;
            return;
        }
    }
    rect_overrides_.push_back({path, rect});
}

void UIContext::clear_rect_override(const std::string& path) {
    rect_overrides_.erase(std::remove_if(rect_overrides_.begin(), rect_overrides_.end(),
                                         [&](const RectOverride& o) { return o.path == path; }),
                          rect_overrides_.end());
}

void UIContext::clear_rect_overrides() { rect_overrides_.clear(); }

// After solve_layout_: each overridden node is placed again with the override as its frame, so its
// subtree follows. Ancestors go first (a descendant's own override then wins), ties in setting order.
void UIContext::apply_rect_overrides_() {
    std::vector<Pending> pending;
    pending.reserve(rect_overrides_.size());
    for (std::size_t i = 0; i < rect_overrides_.size(); ++i) {
        Node* n = find(rect_overrides_[i].path);
        if (!n || !n->visible) continue;
        pending.push_back({n, rect_overrides_[i].rect, path_depth(n->resolved_path), i});
    }
    std::stable_sort(pending.begin(), pending.end(), [](const Pending& a, const Pending& b) {
        return a.depth < b.depth;
    });
    for (const auto& p : pending) {
        const std::string parent = parent_of(p.node->resolved_path);
        measure_(*p.node);  // the subtree's intrinsic sizes again, as update() had them before placing
        solve_layout_(*p.node, p.rect, parent);
    }
}

} // namespace ergo::ui_kit
