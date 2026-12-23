#pragma once
/// Native tab of "situation" (spec/feature/tool/situation.md), five sections: the list of
/// definitions per layer, one definition's detail (description, condition, values), its stage
/// recipes, its assets, and the running game. A try reaches the game only; saving is a separate
/// button. Operations on the game that cannot be done now are shown as a line with the reason
/// instead of a button.
#include "api_view.h"
#include "situation_view_model.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>

namespace ergo::studio::plugins::situation {
class SituationPlugin;
}

namespace ergo::studio::views {

class SituationView final : public ApiView {
public:
    /// The tab of `plugin` (the "situation" plugin, or anything that speaks its routes).
    explicit SituationView(host::IPlugin& plugin);

    /// Also changes when a game connects, leaves or reports (the plugin's live revision).
    uint64_t view_revision() const override;

protected:
    void render(ui::ViewBuilder& b) override;
    void on_first_show() override;

private:
    using Json = common::jsonm::JsonValue;

    // situation_view.cpp: the list and the detail
    void render_list(ui::ViewBuilder& b, const Json& set);
    void render_list_tools(ui::ViewBuilder& b, const Json& set);
    void render_findings(ui::ViewBuilder& b, const Json* findings, const std::string& title);
    void render_detail(ui::ViewBuilder& b, const Json& set);
    void render_condition(ui::ViewBuilder& b);
    void render_values(ui::ViewBuilder& b, const Json& set);
    void render_tried(ui::ViewBuilder& b, const Json& set);
    void open(const std::string& id);
    void reload_all();
    void take_loaded_definition();
    void create(const Json& set);
    void save(const Json& definition);
    void save_fields(const Json& set);
    void write_tried(const Json& set);
    void remove(const std::string& id);

    // situation_view_live.cpp: recipes, assets, the running game
    void render_stages(ui::ViewBuilder& b);
    void render_reports(ui::ViewBuilder& b);
    void render_assets(ui::ViewBuilder& b);
    void render_live(ui::ViewBuilder& b);
    void render_facts(ui::ViewBuilder& b, const Json& game);
    void refresh_live();
    /// A button that runs `on_click`, or the line "<text> (押せません: reason)" when the game
    /// cannot do the live operation `op` now.
    void live_button(ui::ViewBuilder& b, const std::string& text, const std::string& op, ui::ClickFn on_click);
    /// POST /api/live/<op> with `body` (the chosen game is added); the answer goes to the notice.
    void send_live(const std::string& op, Json body, const std::string& done_text);
    void save_stage_text();
    void assign(const std::string& asset, const std::string& kind);
    const Json* current_game() const;

    plugins::situation::SituationPlugin* live_source_ = nullptr;   ///< null for a plugin of another class
    uint64_t                             seen_live_   = 0;         ///< live revision the "live" slot was asked at

    std::string                         selected_;          ///< the definition shown
    bool                                fresh_ = false;     ///< set by the worker, taken by render
    situation_model::DefinitionFields   fields_;            ///< the form
    std::string                         layer_filter_, search_, new_id_;
    std::map<std::string, std::string>  tried_;             ///< values sent to the game, not saved
    std::set<std::string>               chosen_;            ///< tried keys to write into the definition
    std::string                         stage_text_;        ///< the recipe being edited (JSON)
    std::string                         capture_id_;        ///< the id a captured recipe is asked under
    std::map<std::string, std::string>  assign_text_;       ///< asset -> file or name typed for it
    std::string                         file_query_;        ///< search text of the candidate files
    std::string                         assign_target_;     ///< the asset a clicked candidate file goes to
    std::string                         app_;               ///< the game operations go to ("" = the only one)
    std::string                         fact_name_, fact_value_;
};

} // namespace ergo::studio::views
