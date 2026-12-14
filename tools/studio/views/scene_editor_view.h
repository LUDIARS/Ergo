#pragma once
/// The scene_editor tab (spec/feature/tool/scene_editor.md): the scenes the engines publish,
/// the selected scene's actor tree, and for the selected actor its name / parent / position /
/// scale as fields sent as patches. Actors are added, duplicated and removed, and the scene is
/// saved, through the plugin's structural edits: the engine applies them and publishes again,
/// so the tab only ever shows the engine's state.
///
/// The fields are refilled only when the selection changes, so a publish from the engine
/// does not overwrite what is being typed.
#include "plugins/scene_editor/scene_editor_plugin.h"

#include "ergo/studio/ui/plugin_view.h"

#include <string>

namespace ergo::studio::views {

class SceneEditorView final : public host::IPluginView {
public:
    explicit SceneEditorView(plugins::scene_editor::SceneEditorPlugin& plugin) : plugin_(plugin) {}

    uint64_t view_revision() const override { return plugin_.revision() + local_revision_; }
    void     build(ui::ViewBuilder& b) override;

private:
    struct Fields {
        std::string name, parent, pos, scale;
    };
    void select(const std::string& scene, const std::string& actor,
                const plugins::scene_editor::ActorSummary* summary);
    void note(std::string text, bool ok);

    plugins::scene_editor::SceneEditorPlugin& plugin_;
    std::string scene_, actor_;
    Fields      fields_;
    std::string new_id_, new_name_;
    std::string notice_;
    bool        notice_ok_ = true;
    uint64_t    local_revision_ = 0;
};

/// "1, 2.5, -3" -> three numbers; false when it is not exactly three finite numbers.
bool parse_vec3(const std::string& text, std::array<double, 3>& out);
/// Three numbers as "1, 2.5, -3" (shortest form).
std::string vec3_text(const std::array<double, 3>& v);
/// `base` + "_copy", then "_copy2", ... until no actor of `scene` has the id.
std::string free_copy_id(const plugins::scene_editor::SceneInfo& scene, const std::string& base);

} // namespace ergo::studio::views
