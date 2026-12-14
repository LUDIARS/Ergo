#pragma once
/// The built-in plugins of ergo_studio.exe, in tab order.
#include "studio_settings.h"
#include "plugins/common/profile_source.h"
#include "plugins/asset_import/asset_import_plugin.h"
#include "plugins/tables/tables_plugin.h"

#include "ergo/studio/host/plugin.h"

#include <memory>
#include <vector>

namespace ergo::studio::app {

/// `profiles`: what the game-ops plugins (services, tuning, git, assets, play) look at
/// (the project open in the launcher). `tables`: where the "tables" plugin finds the plugins that
/// declare data tables, attached once the plugin host exists (null = a source nothing attaches to).
std::vector<host::PluginFactory> builtin_plugins(const StudioSettings& s,
                                                 std::shared_ptr<const plugins::IProfileSource> profiles,
                                                 plugins::asset_import::RequestPreview preview = {},
                                                 std::shared_ptr<plugins::tables::TableSources> tables = nullptr);

} // namespace ergo::studio::app
