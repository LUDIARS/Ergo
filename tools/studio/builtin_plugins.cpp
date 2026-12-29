#include "builtin_plugins.h"
#include "utf8_path.h"

#ifdef ERGO_STUDIO_HAS_ASSET_IMPORT
#include "plugins/asset_import/asset_import_plugin.h"
#endif
#include "plugins/assets/assets_plugin.h"
#include "plugins/git/git_plugin.h"
#include "plugins/play/play_plugin.h"
#include "plugins/web/web_plugin.h"
#include "plugins/bgm_lab/bgm_lab_plugin.h"
#include "plugins/sfx_lab/sfx_lab_plugin.h"
#include "lesson_variables.h"
#include "plugins/lesson/lesson_plugin.h"
#include "plugins/log/log_plugin.h"
#include "plugins/lookdev/lookdev_plugin.h"
#include "plugins/musa_melpomene/melpomene_plugin.h"
#include "plugins/musa_terpsichore/terpsichore_plugin.h"
#include "plugins/musa_thaleia/thaleia_plugin.h"
#include "plugins/particle/particle_plugin.h"
#include "plugins/pictor_perf/pictor_perf_plugin.h"
#include "plugins/profile/profile_plugin.h"
#include "plugins/render_pipeline/render_pipeline_plugin.h"
#include "plugins/rive/rive_plugin.h"
#include "plugins/scene_editor/scene_editor_plugin.h"
#include "plugins/services/services_plugin.h"
#if defined(ERGO_STUDIO_HAS_SITUATION)
#include "plugins/situation/situation_plugin.h"
#endif
#include "plugins/studio/studio_plugin.h"
#include "plugins/tables/tables_plugin.h"
#include "plugins/tuning/tuning_plugin.h"
#include "plugins/ui_layout/ui_layout_plugin.h"
#include "plugins/variable/variable_plugin.h"
#include "plugins/variable/variable_registry.h"
#include "plugins/vfx_breed/vfx_breed_plugin.h"
#include "plugins/vfx_suggest/vfx_suggest_plugin.h"
#include "plugins/visus/visus_plugin.h"
#include "plugins/weathering/weathering_plugin.h"
#include "views/lesson_view.h"
#if defined(ERGO_STUDIO_HAS_SONUS)
#include "plugins/sonus/sonus_plugin.h"
#include "views/sonus_view.h"
#endif

#include "ergo/studio/platform/clipboard.h"

namespace ergo::studio::app {

std::vector<host::PluginFactory> builtin_plugins(const StudioSettings& s,
                                                 std::shared_ptr<const plugins::IProfileSource> profiles,
                                                 [[maybe_unused]] plugins::asset_import::RequestPreview preview,
                                                 std::shared_ptr<plugins::tables::TableSources> tables) {
    namespace p = ergo::studio::plugins;
    std::vector<host::PluginFactory> f;
    // The lesson plugin reads and sets the game's variables through the variable plugin.
    const auto game_variables = std::make_shared<GameVariableBridge>();
    f.push_back([s](const host::LogFn& log) {
        return p::studio::make_studio_plugin(s.studio, utf8_path(s.sdk_dir), log);
    });
    f.push_back([game_variables](const host::LogFn& log) { return make_bridged_variable_plugin(game_variables, log); });
    // The look-dev table's columns are the look variables the running game publishes.
    f.push_back([cfg = s.studio, game_variables](const host::LogFn& log) {
        return p::lookdev::make_lookdev_plugin(cfg, log, [game_variables] {
            std::vector<p::lookdev::LookVariable> out;
            for (const auto& v : game_variables->vars()) out.push_back({v.name, v.kind, v.meta});
            return out;
        });
    });
    // Procedural dirt & rust designer tuning + per-mesh UV rust placement zones (Pictor UBO bridge).
    f.push_back([cfg = s.studio](const host::LogFn& log) {
        return p::weathering::make_weathering_plugin(cfg, log);
    });
    // Game workspace operations (services, tuning versions, git), driven by the open project's profile.
    f.push_back([cfg = s.studio, profiles](const host::LogFn& log) {
        return p::services::make_services_plugin(cfg, profiles, log);
    });
    f.push_back([home = s.studio.home, profiles](const host::LogFn& log) {
        return p::tuning::make_tuning_plugin(home, profiles, log);
    });
    // Data tables of the plugins in use (spec/feature/tool/data-tables.md), compared with the game's variables.
    if (!tables) tables = std::make_shared<p::tables::TableSources>();
    f.push_back([home = s.studio.home, profiles, tables, game_variables](const host::LogFn& log) {
        return p::tables::make_tables_plugin(tables, profiles, home,
                                             [game_variables](const std::string& name) -> std::optional<host::JsonValue> {
                                                 const auto v = game_variables->find(name);
                                                 if (!v) return std::nullopt;
                                                 return v->value;
                                             },
                                             log);
    });
    f.push_back([cfg = s.studio, profiles](const host::LogFn& log) {
        return p::git::make_git_plugin(profiles, cfg.request_timeout_ms, log);
    });
    // The Studio in a browser (spec/feature/tool/web.md) and the asset list it shows.
    f.push_back([profiles](const host::LogFn& log) { return p::assets::make_assets_plugin(profiles, log); });
#ifdef ERGO_STUDIO_HAS_ASSET_IMPORT
    f.push_back([profiles, preview](const host::LogFn& log) {
        return p::asset_import::make_asset_import_plugin(profiles, preview, log);
    });
#endif
    f.push_back([cfg = p::web::WebConfig{s.public_hosts}](const host::LogFn& log) {
        return p::web::make_web_plugin(cfg, log);
    });
    // The procedural sound effect lab: a browser page that synthesizes and plays (spec/feature/tool/sfx_lab.md).
    f.push_back(&p::sfx_lab::make_sfx_lab_plugin);
    // The BGM lab: a project's Sonus score music, its transitions and voicing (spec/feature/tool/bgm_lab.md).
    f.push_back([dir = s.bgm_dir](const host::LogFn& log) {
        return p::bgm_lab::make_bgm_lab_plugin(dir.empty() ? std::filesystem::path() : utf8_path(dir), log);
    });
    // Remote play: build, run and stream the profiles' games (spec/feature/tool/play.md).
    f.push_back([profiles](const host::LogFn& log) { return p::play::make_play_plugin(profiles, log); });
    f.push_back(&p::particle::make_particle_plugin);
    f.push_back([cfg = s.studio, profiles](const host::LogFn& log) {
        return p::scene_editor::make_scene_editor_plugin(cfg, profiles, log);
    });
#if defined(ERGO_STUDIO_HAS_SITUATION)
    // Situations: edit the set of the open project and try it on the running game
    // (spec/feature/tool/situation.md). Built when ergo_situation is (ERGO_BUILD_SITUATION).
    f.push_back([profiles](const host::LogFn& log) { return p::situation::make_situation_plugin(profiles, log); });
#endif
    f.push_back(&p::log::make_log_plugin);
    f.push_back(&p::profile::make_profile_plugin);
    f.push_back(&p::pictor_perf::make_pictor_perf_plugin);
    f.push_back([dir = s.pictor_profile_dir](const host::LogFn& log) {
        return p::render_pipeline::make_render_pipeline_plugin(dir, log);
    });
    f.push_back(&p::rive::make_rive_plugin);
    f.push_back([roots = s.visus_roots](const host::LogFn& log) { return p::visus::make_visus_plugin(roots, log); });
    f.push_back([root = s.ui_layout_root](const host::LogFn& log) {
        return p::ui_layout::make_ui_layout_plugin(root.empty() ? std::filesystem::path() : utf8_path(root), log);
    });
    f.push_back([s](const host::LogFn& log) {
        return p::vfx_suggest::make_vfx_suggest_plugin({s.vfx_backend, s.vfx_model, s.claude_bin}, log);
    });
    f.push_back([s](const host::LogFn& log) {
        return p::vfx_breed::make_vfx_breed_plugin({s.vfx_backend, s.vfx_model, s.claude_bin}, log);
    });
    f.push_back([home = s.user_home](const host::LogFn& log) { return p::musa_melpomene::make_melpomene_plugin(home, log); });
    f.push_back([home = s.user_home](const host::LogFn& log) {
        return p::musa_terpsichore::make_terpsichore_plugin(home, log);
    });
    f.push_back([home = s.user_home](const host::LogFn& log) {
        return p::musa_thaleia::make_thaleia_plugin(p::musa_thaleia::default_thaleia_root(home), log);
    });
    f.push_back([game_variables](const host::LogFn& log) -> std::unique_ptr<host::IPlugin> {
        auto plugin = p::lesson::make_lesson_plugin(game_variables, log);
        plugin->attach_view(std::make_shared<views::LessonView>(*plugin, platform::make_system_clipboard()));
        return plugin;
    });
#if defined(ERGO_STUDIO_HAS_SONUS)
    // Only in builds with Sonus (CMake: Sonus + ERGO_BUILD_STUDIO); otherwise no "sonus" plugin exists.
    f.push_back([cfg = s.sonus](const host::LogFn& log) -> std::unique_ptr<host::IPlugin> {
        auto plugin = p::sonus::make_sonus_plugin(cfg, log);
        plugin->attach_view(std::make_shared<views::SonusView>(*plugin));
        return plugin;
    });
#endif
    return f;
}

} // namespace ergo::studio::app
