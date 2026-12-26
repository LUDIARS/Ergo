#pragma once
/// "weathering" plugin: designer controls for Pictor's zero-texture procedural
/// dirt & rust shader (rust texture/quality & intensity) and per-mesh UV rust
/// placement zones (start_u, start_v, extent_u, extent_v, intensity, roughness_texture).
///
/// HTTP API:
///   GET    /api/health
///   GET    /api/global
///   PUT    /api/global                     patch global rust texture/quality & LOD fade
///   POST   /api/global                     same as PUT
///   GET    /api/presets                    list built-in presets
///   POST   /api/presets/<name>             apply preset and save
///   GET    /api/meshes                     list meshes with rust placement zones
///   GET    /api/meshes/<mesh_id>           fetch mesh placement & zones
///   PUT    /api/meshes/<mesh_id>           replace/upsert mesh placement & zones
///   DELETE /api/meshes/<mesh_id>           delete mesh placement
///   POST   /api/meshes/<mesh_id>/zones     add rust zone (max 8 per mesh)
///   PUT    /api/meshes/<mesh_id>/zones/<i> patch rust zone i (start UV, intensity, texture)
///   DELETE /api/meshes/<mesh_id>/zones/<i> delete rust zone i
///   GET    /api/meshes/<mesh_id>/pictor-ubo export std140 WeatheringParams + MeshRustZones
#include "weathering_store.h"

#include "../studio/studio_config.h"
#include "ergo/studio/host/data_table.h"
#include "ergo/studio/host/plugin.h"

#include <memory>
#include <vector>

namespace ergo::studio::plugins::weathering {

/// Editable Studio data table for material-level dirt & rust quality/intensity.
host::TableSchema weathering_materials_table();

/// Editable Studio data table for per-mesh rust placement zones (start UV + intensity).
host::TableSchema weathering_mesh_zones_table();

class WeatheringPlugin final : public host::IPlugin,
                               public host::IPluginHttp,
                               public host::IPluginHealth,
                               public host::IPluginDataTable {
public:
    WeatheringPlugin(WeatheringStore store, host::LogFn log = {});

    const host::PluginInfo&        info() const override { return info_; }
    host::IPluginHttp*             http() override { return this; }
    host::IPluginHealth*           health() override { return this; }
    host::IPluginDataTable*        data_tables() override { return this; }
    std::vector<host::TableSchema> tables() const override;

    net::HttpResponse handle(const net::HttpRequest& req, const std::string& sub_path) override;
    JsonValue         snapshot() const override;

private:
    net::HttpResponse patch_global(const net::HttpRequest& req);
    net::HttpResponse apply_preset(const std::string& name);
    net::HttpResponse list_meshes() const;
    net::HttpResponse put_mesh(const std::string& mesh_id, const net::HttpRequest& req);
    net::HttpResponse add_zone(const std::string& mesh_id, const net::HttpRequest& req);
    net::HttpResponse update_zone(const std::string& mesh_id, std::size_t index, const net::HttpRequest& req);
    net::HttpResponse delete_zone(const std::string& mesh_id, std::size_t index);

    host::PluginInfo info_;
    WeatheringStore  store_;
    host::LogFn      log_;
};

/// Persists settings under `<studio home>/weathering`.
std::unique_ptr<host::IPlugin> make_weathering_plugin(const studio::StudioConfig& cfg, const host::LogFn& log);

} // namespace ergo::studio::plugins::weathering
