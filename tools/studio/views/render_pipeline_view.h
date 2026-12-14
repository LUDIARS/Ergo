#pragma once
/// The render_pipeline tab (spec/feature/tool/render_pipeline.md): the Pictor profiles, and for
/// the chosen one each render pass with what it reads from which pass (an edge = an
/// input_textures entry that another pass lists in render_targets), its last GPU time
/// ({op:"timing"}), and its node position. Positions are fields; "位置を保存" writes them to the
/// profile's `_editor.nodePositions` through the plugin's save (Pictor skips the key).
#include "plugins/render_pipeline/render_pipeline_plugin.h"

#include "ergo/studio/ui/plugin_view.h"

#include <map>
#include <string>
#include <vector>

namespace ergo::studio::views {

/// One pass of a profile as the tab shows it.
struct PassRow {
    std::string              name;
    bool                     enabled = true;
    std::vector<std::string> outputs;   ///< render_targets
    std::vector<std::string> inputs;    ///< "texture ← producer pass" (producer "" when no pass writes it)
    double                   gpu_us = -1;   ///< -1 = no timing
    std::string              x, y;      ///< node position as text ("" = none saved)
};

/// The passes of a normalised profile, with edges and positions; `timing` is the last
/// {op:"timing", passes:[{id, us}]} frame (or null).
std::vector<PassRow> pass_rows(const common::jsonm::JsonValue& profile, const common::jsonm::JsonValue& timing);

/// The profile with `_editor.nodePositions` set from the rows' x / y. Rows with an empty or
/// non-numeric x or y are left out. False (and `err`) when a field is not a number.
bool with_positions(common::jsonm::JsonValue& profile, const std::vector<PassRow>& rows, std::string& err);

class RenderPipelineView final : public host::IPluginView {
public:
    explicit RenderPipelineView(plugins::render_pipeline::RenderPipelinePlugin& plugin) : plugin_(plugin) {}

    uint64_t view_revision() const override { return plugin_.revision() + local_revision_; }
    void     build(ui::ViewBuilder& b) override;

private:
    void open(const std::string& file);

    plugins::render_pipeline::RenderPipelinePlugin& plugin_;
    std::string           file_;
    common::jsonm::JsonValue profile_;
    std::vector<PassRow>  rows_;   ///< the fields edit these
    std::string           notice_;
    bool                  notice_ok_ = true;
    uint64_t              local_revision_ = 0;
};

} // namespace ergo::studio::views
