/// ILayoutEditor over an ergo_ui_kit tree (§17.2): node rectangle overrides keyed by (scene, target id).
#include <utility>

#include "ergo/live_review/ui_kit_provider.h"
#include "ui_kit_nodes.h"

namespace ergo::live_review {

UiKitLayoutEditor::UiKitLayoutEditor(ui_kit::UIContext& context, UiKitOptions options)
    : context_(context), options_(std::move(options)) {}

void UiKitLayoutEditor::set_scene(const SceneRef& scene) {
    const std::string next = detail::ui_kit_scene_key(scene);
    if (next == scene_) return;
    scene_ = next;
    push_scene_overrides();
}

// The context shows only this scene's overrides (the others stay in the book for when the scene comes back).
void UiKitLayoutEditor::push_scene_overrides() {
    const auto& root = context_.document().root;
    context_.clear_rect_overrides();
    for (const auto& [key, rect] : overrides_) {
        if (key.first != scene_) continue;
        context_.set_rect_override(detail::ui_kit_full_path(root, key.second),
                                   ui_kit::Rect{rect.x, rect.y, rect.w, rect.h});
    }
}

bool UiKitLayoutEditor::editable(const Boundary& boundary) const {
    if (boundary.kind != options_.kind) return false;
    return detail::find_ui_kit_node(context_.document().root, boundary.id) != nullptr;
}

std::optional<HostRect> UiKitLayoutEditor::apply(std::string_view target_id, RectPx rect) {
    const auto& root = context_.document().root;
    if (!detail::find_ui_kit_node(root, target_id)) return std::nullopt;
    if (!(rect.w > 0.0f) || !(rect.h > 0.0f)) return std::nullopt;
    const float  scale = options_.scale > 0.0f ? options_.scale : 1.0f;
    const RectPx ui{rect.x * scale, rect.y * scale, rect.w * scale, rect.h * scale};
    overrides_[{scene_, std::string(target_id)}] = ui;
    context_.set_rect_override(detail::ui_kit_full_path(root, target_id), ui_kit::Rect{ui.x, ui.y, ui.w, ui.h});
    HostRect host;
    host.unit = "px";
    host.x    = ui.x;
    host.y    = ui.y;
    host.w    = ui.w;
    host.h    = ui.h;
    return host;
}

void UiKitLayoutEditor::revert(std::string_view target_id) {
    overrides_.erase({scene_, std::string(target_id)});
    context_.clear_rect_override(detail::ui_kit_full_path(context_.document().root, target_id));
}

} // namespace ergo::live_review
