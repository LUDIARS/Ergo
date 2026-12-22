#pragma once
/// Node lookup and boundary building over an ergo_ui_kit tree (private to ergo_live_review_ui_kit).

#include <string>
#include <string_view>
#include <vector>

#include "ergo/live_review/providers.h"
#include "ergo/live_review/ui_kit_provider.h"
#include "ergo/ui_kit/ui_kit.h"

namespace ergo::live_review::detail {

/// The node whose target id (path without the root segment) is `target_id`; null when none.
const ui_kit::Node* find_ui_kit_node(const ui_kit::Node& root, std::string_view target_id);

/// "Root/" + target id: the path UIContext::find and set_rect_override take.
std::string ui_kit_full_path(const ui_kit::Node& root, std::string_view target_id);

/// Visible nodes under `ui_px` (ui_kit px), innermost first, the root excluded. A child placed outside its
/// parent (an override) is still found.
std::vector<const ui_kit::Node*> ui_kit_nodes_at(const ui_kit::Node& root, float x, float y);

Boundary ui_kit_boundary(const ui_kit::Node& root, const ui_kit::Node& node, const UiKitOptions& options);

/// The live review scene key rule (layout id, then frame id, then name).
std::string ui_kit_scene_key(const SceneRef& scene);

} // namespace ergo::live_review::detail
