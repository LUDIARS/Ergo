#pragma once
/// ergo_live_review_ui_kit: the live review's boundary and layout providers over an ergo_ui_kit tree
/// (§5.2 IBoundaryProvider / ILayoutEditor, §17.2).
///
/// - A node's target id is its resolved path without the root segment ("HUD/HPBar"); `path` is the same.
/// - Boundaries are the visible nodes under the point, innermost first (the root is not one).
/// - The layout editor overrides node rectangles with UIContext::set_rect_override. Its overrides are keyed by
///   (scene, target id): an id moved in one scene does not move the same id in another scene, and coming back
///   to the scene shows the override again. Nothing is written to the document or to files (EG-LR-9).
///   Call set_scene() before Session::set_scene() when the app changes scenes.
/// - Coordinates: viewport logical px times `scale` = ui_kit screen px. HostRect is ui_kit px (unit "px").

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ergo/live_review/providers.h"
#include "ergo/live_review/types.h"

namespace ergo::ui_kit {
class UIContext;
struct Node;
} // namespace ergo::ui_kit

namespace ergo::live_review {

struct UiKitOptions {
    float       scale = 1.0f;  ///< ui_kit px per viewport logical px
    std::string kind  = "ui";  ///< Boundary::kind of the nodes
    /// target id → Praeforma scene element id, written as attrs {"pfId": …} (§17.5 link by pfId).
    std::map<std::string, std::string> pf_ids;
};

/// "HUD/HPBar" for the node at "Root/HUD/HPBar"; empty for the root.
std::string ui_kit_target_id(const ui_kit::Node& root, const ui_kit::Node& node);

class UiKitBoundaries final : public IBoundaryProvider {
public:
    /// `context` outlives the provider; its last update() gives the rectangles.
    explicit UiKitBoundaries(const ui_kit::UIContext& context, UiKitOptions options = {});
    std::vector<Boundary> hit(PointPx point) const override;

private:
    const ui_kit::UIContext& context_;
    UiKitOptions             options_;
};

class UiKitLayoutEditor final : public ILayoutEditor {
public:
    explicit UiKitLayoutEditor(ui_kit::UIContext& context, UiKitOptions options = {});

    /// The scene now shown. The overrides of the previous scene leave the context, this scene's come back.
    void set_scene(const SceneRef& scene);

    bool                    editable(const Boundary& boundary) const override;
    std::optional<HostRect> apply(std::string_view target_id, RectPx rect) override;
    void                    revert(std::string_view target_id) override;

    std::size_t override_count() const { return overrides_.size(); }  ///< every scene

private:
    using Key = std::pair<std::string, std::string>;  ///< (scene, target id)

    void push_scene_overrides();

    ui_kit::UIContext&                     context_;
    UiKitOptions                           options_;
    std::string           scene_;
    std::map<Key, RectPx> overrides_;  ///< ui_kit px
};

} // namespace ergo::live_review
