#pragma once
/// Persistent store for designer-tunable procedural dirt & rust settings and
/// per-mesh UV rust placement zones (1:1 with Pictor's WeatheringParams 112 B
/// and MeshRustZones 272 B std140 UBOs).
#include "../common/json_util.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::plugins::weathering {

inline constexpr std::size_t kMaxRustZonesPerMesh = 8;

/// Global / material-level procedural weathering controls (matches Pictor ProceduralWeatheringParams).
struct WeatheringGlobalConfig {
    bool   enabled                 = true;
    double dirt_color[3]           = {0.075, 0.070, 0.062};
    double dirt_intensity          = 0.50;
    double rust_color_core[3]      = {0.16, 0.045, 0.018};
    double rust_intensity          = 0.45;
    double rust_color_edge[3]      = {0.36, 0.115, 0.032};
    double rust_metallic_affinity  = 0.80;

    // Designer rust texture / quality controls (std140 vec4 rustQuality)
    double rust_roughness_base     = 0.84; // [0.35..0.98]
    double rust_grain_scale        = 1.45; // [0.40..6.00]
    double rust_blister_contrast   = 1.00; // [0.40..2.50]
    double rust_albedo_darken      = 0.00; // [0.00..0.85]

    // World-space cloud noise & surface modulation
    double world_scale             = 0.90;
    double dirt_streak_y           = 0.25;
    double cloud_warp              = 0.58;
    double bump_strength           = 0.30;
    double cavity_up_bias          = 0.50;
    double ground_splash_height    = 1.60;

    // Near-LOD gating (LOD0 only by default)
    double lod_fade_start          = 18.0;
    double lod_fade_end            = 30.0;
    int    max_lod                 = 0;
    int    max_octaves             = 4;
};

/// One rust placement zone on a specific mesh (matches Pictor MeshRustZone).
struct RustZoneEntry {
    std::string label;
    double      start_u           = 0.0;  // 開始UV U
    double      start_v           = 0.0;  // 開始UV V
    double      extent_u          = 0.25; // UV範囲幅 (>= 0.01)
    double      extent_v          = 0.25; // UV範囲高さ (>= 0.01)
    double      intensity         = 0.70; // サビ度合い [0..1]
    double      roughness_texture = 0.82; // サビのザラつき質感 [0..1]
    double      spread_softness   = 0.35; // 境界のにじみ [0.02..1.0]
    double      seed_offset       = 0.0;  // ノイズシードずらし
};

/// Per-mesh rust placement document (up to kMaxRustZonesPerMesh = 8 zones).
struct MeshRustPlacement {
    std::string                mesh_id;
    bool                       zones_only = false; // kRustZoneFlagZonesOnly
    std::vector<RustZoneEntry> zones;
};

/// True if `mesh_id` is safe as a single filename stem ([A-Za-z0-9_.-]+, no "..").
bool is_valid_mesh_id(const std::string& mesh_id);

/// FNV-1a 32-bit hash matching MeshRustZoneTable::mesh_id_hash.
std::uint32_t hash_mesh_id(const std::string& mesh_id);

/// Clamp every numeric field of `cfg` into its safe GPU range.
void sanitize_global(WeatheringGlobalConfig& cfg);

/// Clamp every numeric field of `zone` into its safe GPU range.
void sanitize_zone(RustZoneEntry& zone);

/// Built-in preset lookup ("urban_concrete_dirt", "weathered_steel_rust", "shibuya_alley_grime", "disabled").
std::optional<WeatheringGlobalConfig> preset_by_name(const std::string& name);
std::vector<std::string>              preset_names();

JsonValue global_to_json(const WeatheringGlobalConfig& cfg);
void      apply_global_patch(WeatheringGlobalConfig& cfg, const JsonValue& patch);

JsonValue zone_to_json(const RustZoneEntry& z);
void      apply_zone_patch(RustZoneEntry& z, const JsonValue& patch);

JsonValue         mesh_to_json(const MeshRustPlacement& mesh);
MeshRustPlacement mesh_from_json(const std::string& mesh_id, const JsonValue& obj);

/// Disk-backed store under `<root>/global.json` and `<root>/meshes/<mesh_id>.json`.
/// When `root` is empty, operates cleanly in memory without touching disk.
class WeatheringStore {
public:
    explicit WeatheringStore(std::filesystem::path root = {});

    const std::filesystem::path& root_dir() const { return root_; }

    WeatheringGlobalConfig load_global() const;
    bool                   save_global(WeatheringGlobalConfig cfg, std::string& err);

    std::vector<std::string>         list_meshes() const;
    std::optional<MeshRustPlacement> load_mesh(const std::string& mesh_id, std::string& err) const;
    bool                             save_mesh(MeshRustPlacement mesh, std::string& err);
    bool                             delete_mesh(const std::string& mesh_id, std::string& err);

    bool add_zone(const std::string& mesh_id, RustZoneEntry zone, MeshRustPlacement& out, std::string& err);
    bool update_zone(const std::string& mesh_id, std::size_t index, const JsonValue& patch,
                     MeshRustPlacement& out, std::string& err);
    bool remove_zone(const std::string& mesh_id, std::size_t index, MeshRustPlacement& out, std::string& err);

    /// Export exact Pictor std140 UBO payloads (`weathering_params` 112 B + `mesh_rust_zones` 272 B).
    JsonValue export_pictor_ubo(const std::string& mesh_id) const;

private:
    std::filesystem::path global_path() const;
    std::filesystem::path meshes_dir() const;
    std::filesystem::path mesh_path(const std::string& mesh_id) const;

    std::filesystem::path  root_;
    WeatheringGlobalConfig mem_global_{};
    std::vector<MeshRustPlacement> mem_meshes_;
};

} // namespace ergo::studio::plugins::weathering
