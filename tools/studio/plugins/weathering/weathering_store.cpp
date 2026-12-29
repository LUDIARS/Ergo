#include "weathering_store.h"

#include "../common/json_parse.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace ergo::studio::plugins::weathering {
namespace fs = std::filesystem;

namespace {

void read_number(const JsonValue& obj, const char* key, double& dst) {
    const JsonValue* v = field(obj, key);
    if (v != nullptr && v->is_number()) dst = v->as_number();
}

void read_int(const JsonValue& obj, const char* key, int& dst) {
    const JsonValue* v = field(obj, key);
    if (v != nullptr && v->is_number()) dst = static_cast<int>(v->as_number());
}

void read_bool(const JsonValue& obj, const char* key, bool& dst) {
    const JsonValue* v = field(obj, key);
    if (v != nullptr && v->is_bool()) dst = v->as_bool();
}

void read_rgb(const JsonValue& obj, const char* key, double dst[3]) {
    const JsonValue* v = field(obj, key);
    if (v == nullptr || !v->is_array() || v->a->size() < 3) return;
    for (std::size_t i = 0; i < 3; ++i) {
        if ((*v->a)[i].is_number()) dst[i] = (*v->a)[i].as_number();
    }
}

JsonValue make_rgb(const double c[3]) {
    JsonValue arr = JsonValue::make_array();
    arr.push(jnum(c[0]));
    arr.push(jnum(c[1]));
    arr.push(jnum(c[2]));
    return arr;
}

std::optional<std::string> read_text_file(const fs::path& p) {
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) return std::nullopt;
    std::ostringstream oss;
    oss << ifs.rdbuf();
    return oss.str();
}

bool write_text_file(const fs::path& p, const std::string& text, std::string& err) {
    std::error_code ec;
    if (p.has_parent_path()) {
        fs::create_directories(p.parent_path(), ec);
        if (ec) {
            err = "failed to create directory: " + ec.message();
            return false;
        }
    }
    std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        err = "failed to open file for write";
        return false;
    }
    ofs.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!ofs) {
        err = "failed to write file";
        return false;
    }
    return true;
}

} // namespace

bool is_valid_mesh_id(const std::string& mesh_id) {
    if (mesh_id.empty() || mesh_id.size() > 128) return false;
    if (mesh_id == "." || mesh_id == ".." || mesh_id.find("..") != std::string::npos) return false;
    for (unsigned char c : mesh_id) {
        if (!(std::isalnum(c) || c == '_' || c == '-' || c == '.')) return false;
    }
    return true;
}

std::uint32_t hash_mesh_id(const std::string& mesh_id) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : mesh_id) {
        h ^= static_cast<std::uint32_t>(c);
        h *= 16777619u;
    }
    return h;
}

void sanitize_global(WeatheringGlobalConfig& cfg) {
    for (int i = 0; i < 3; ++i) {
        cfg.dirt_color[i]      = std::clamp(cfg.dirt_color[i], 0.0, 1.0);
        cfg.rust_color_core[i] = std::clamp(cfg.rust_color_core[i], 0.0, 1.0);
        cfg.rust_color_edge[i] = std::clamp(cfg.rust_color_edge[i], 0.0, 1.0);
    }
    cfg.dirt_intensity         = std::clamp(cfg.dirt_intensity, 0.0, 1.0);
    cfg.rust_intensity         = std::clamp(cfg.rust_intensity, 0.0, 1.0);
    cfg.rust_metallic_affinity = std::clamp(cfg.rust_metallic_affinity, 0.0, 1.0);

    cfg.rust_roughness_base    = std::clamp(cfg.rust_roughness_base, 0.35, 0.98);
    cfg.rust_grain_scale       = std::clamp(cfg.rust_grain_scale, 0.40, 6.00);
    cfg.rust_blister_contrast  = std::clamp(cfg.rust_blister_contrast, 0.40, 2.50);
    cfg.rust_albedo_darken     = std::clamp(cfg.rust_albedo_darken, 0.00, 0.85);

    cfg.world_scale            = std::clamp(cfg.world_scale, 0.05, 10.0);
    cfg.dirt_streak_y          = std::clamp(cfg.dirt_streak_y, 0.0, 2.0);
    cfg.cloud_warp             = std::clamp(cfg.cloud_warp, 0.0, 2.0);
    cfg.bump_strength          = std::clamp(cfg.bump_strength, 0.0, 1.0);
    cfg.cavity_up_bias         = std::clamp(cfg.cavity_up_bias, 0.0, 1.0);
    cfg.ground_splash_height   = std::clamp(cfg.ground_splash_height, 0.0, 20.0);

    cfg.lod_fade_start         = std::clamp(cfg.lod_fade_start, 0.0, 200.0);
    cfg.lod_fade_end           = std::clamp(cfg.lod_fade_end, cfg.lod_fade_start + 0.1, 300.0);
    cfg.max_lod                = std::clamp(cfg.max_lod, 0, 3);
    cfg.max_octaves            = std::clamp(cfg.max_octaves, 1, 4);
}

void sanitize_zone(RustZoneEntry& zone) {
    zone.extent_u          = std::clamp(zone.extent_u, 0.01, 16.0);
    zone.extent_v          = std::clamp(zone.extent_v, 0.01, 16.0);
    zone.intensity         = std::clamp(zone.intensity, 0.0, 1.0);
    zone.roughness_texture = std::clamp(zone.roughness_texture, 0.0, 1.0);
    zone.spread_softness   = std::clamp(zone.spread_softness, 0.02, 1.0);
}

std::vector<std::string> preset_names() {
    return {"shibuya_alley_grime", "weathered_steel_rust", "urban_concrete_dirt", "disabled"};
}

std::optional<WeatheringGlobalConfig> preset_by_name(const std::string& name) {
    WeatheringGlobalConfig cfg;
    if (name == "shibuya_alley_grime") {
        cfg.enabled                = true;
        cfg.dirt_intensity         = 0.50;
        cfg.rust_intensity         = 0.45;
        cfg.rust_metallic_affinity = 0.80;
        cfg.world_scale            = 0.90;
        cfg.dirt_streak_y          = 0.25;
        cfg.cloud_warp             = 0.58;
        cfg.bump_strength          = 0.30;
        cfg.cavity_up_bias         = 0.50;
        cfg.ground_splash_height   = 1.60;
        return cfg;
    }
    if (name == "weathered_steel_rust") {
        cfg.enabled                = true;
        cfg.dirt_intensity         = 0.35;
        cfg.rust_intensity         = 0.72;
        cfg.rust_metallic_affinity = 0.70;
        cfg.rust_roughness_base    = 0.88;
        cfg.rust_grain_scale       = 1.65;
        cfg.rust_blister_contrast  = 1.25;
        cfg.rust_albedo_darken     = 0.12;
        cfg.world_scale            = 1.15;
        cfg.dirt_streak_y          = 0.35;
        cfg.cloud_warp             = 0.65;
        cfg.bump_strength          = 0.38;
        cfg.cavity_up_bias         = 0.40;
        cfg.ground_splash_height   = 1.20;
        return cfg;
    }
    if (name == "urban_concrete_dirt") {
        cfg.enabled                = true;
        cfg.dirt_intensity         = 0.55;
        cfg.rust_intensity         = 0.08;
        cfg.rust_metallic_affinity = 0.90;
        cfg.world_scale            = 0.75;
        cfg.dirt_streak_y          = 0.22;
        cfg.cloud_warp             = 0.60;
        cfg.bump_strength          = 0.20;
        cfg.cavity_up_bias         = 0.55;
        cfg.ground_splash_height   = 1.80;
        return cfg;
    }
    if (name == "disabled") {
        cfg.enabled        = false;
        cfg.dirt_intensity = 0.0;
        cfg.rust_intensity = 0.0;
        return cfg;
    }
    return std::nullopt;
}

JsonValue global_to_json(const WeatheringGlobalConfig& cfg) {
    return jobj({
        {"enabled", jbool(cfg.enabled)},
        {"dirt_color", make_rgb(cfg.dirt_color)},
        {"dirt_intensity", jnum(cfg.dirt_intensity)},
        {"rust_color_core", make_rgb(cfg.rust_color_core)},
        {"rust_intensity", jnum(cfg.rust_intensity)},
        {"rust_color_edge", make_rgb(cfg.rust_color_edge)},
        {"rust_metallic_affinity", jnum(cfg.rust_metallic_affinity)},
        {"rust_roughness_base", jnum(cfg.rust_roughness_base)},
        {"rust_grain_scale", jnum(cfg.rust_grain_scale)},
        {"rust_blister_contrast", jnum(cfg.rust_blister_contrast)},
        {"rust_albedo_darken", jnum(cfg.rust_albedo_darken)},
        {"world_scale", jnum(cfg.world_scale)},
        {"dirt_streak_y", jnum(cfg.dirt_streak_y)},
        {"cloud_warp", jnum(cfg.cloud_warp)},
        {"bump_strength", jnum(cfg.bump_strength)},
        {"cavity_up_bias", jnum(cfg.cavity_up_bias)},
        {"ground_splash_height", jnum(cfg.ground_splash_height)},
        {"lod_fade_start", jnum(cfg.lod_fade_start)},
        {"lod_fade_end", jnum(cfg.lod_fade_end)},
        {"max_lod", jnum(static_cast<double>(cfg.max_lod))},
        {"max_octaves", jnum(static_cast<double>(cfg.max_octaves))},
    });
}

void apply_global_patch(WeatheringGlobalConfig& cfg, const JsonValue& patch) {
    if (!patch.is_object()) return;
    read_bool(patch, "enabled", cfg.enabled);
    read_rgb(patch, "dirt_color", cfg.dirt_color);
    read_number(patch, "dirt_intensity", cfg.dirt_intensity);
    read_rgb(patch, "rust_color_core", cfg.rust_color_core);
    read_number(patch, "rust_intensity", cfg.rust_intensity);
    read_rgb(patch, "rust_color_edge", cfg.rust_color_edge);
    read_number(patch, "rust_metallic_affinity", cfg.rust_metallic_affinity);
    read_number(patch, "rust_roughness_base", cfg.rust_roughness_base);
    read_number(patch, "rust_grain_scale", cfg.rust_grain_scale);
    read_number(patch, "rust_blister_contrast", cfg.rust_blister_contrast);
    read_number(patch, "rust_albedo_darken", cfg.rust_albedo_darken);
    read_number(patch, "world_scale", cfg.world_scale);
    read_number(patch, "dirt_streak_y", cfg.dirt_streak_y);
    read_number(patch, "cloud_warp", cfg.cloud_warp);
    read_number(patch, "bump_strength", cfg.bump_strength);
    read_number(patch, "cavity_up_bias", cfg.cavity_up_bias);
    read_number(patch, "ground_splash_height", cfg.ground_splash_height);
    read_number(patch, "lod_fade_start", cfg.lod_fade_start);
    read_number(patch, "lod_fade_end", cfg.lod_fade_end);
    read_int(patch, "max_lod", cfg.max_lod);
    read_int(patch, "max_octaves", cfg.max_octaves);
    sanitize_global(cfg);
}

JsonValue zone_to_json(const RustZoneEntry& z) {
    return jobj({
        {"label", jstr(z.label)},
        {"start_u", jnum(z.start_u)},
        {"start_v", jnum(z.start_v)},
        {"extent_u", jnum(z.extent_u)},
        {"extent_v", jnum(z.extent_v)},
        {"intensity", jnum(z.intensity)},
        {"roughness_texture", jnum(z.roughness_texture)},
        {"spread_softness", jnum(z.spread_softness)},
        {"seed_offset", jnum(z.seed_offset)},
    });
}

void apply_zone_patch(RustZoneEntry& z, const JsonValue& patch) {
    if (!patch.is_object()) return;
    if (const JsonValue* lbl = field(patch, "label"); lbl != nullptr && lbl->is_string()) {
        z.label = lbl->as_string();
    }
    read_number(patch, "start_u", z.start_u);
    read_number(patch, "start_v", z.start_v);
    read_number(patch, "extent_u", z.extent_u);
    read_number(patch, "extent_v", z.extent_v);
    read_number(patch, "intensity", z.intensity);
    read_number(patch, "roughness_texture", z.roughness_texture);
    read_number(patch, "spread_softness", z.spread_softness);
    read_number(patch, "seed_offset", z.seed_offset);
    sanitize_zone(z);
}

JsonValue mesh_to_json(const MeshRustPlacement& mesh) {
    JsonValue zones = JsonValue::make_array();
    for (const auto& z : mesh.zones) zones.push(zone_to_json(z));
    return jobj({
        {"mesh_id", jstr(mesh.mesh_id)},
        {"mesh_id_hash", jnum(static_cast<double>(hash_mesh_id(mesh.mesh_id)))},
        {"zones_only", jbool(mesh.zones_only)},
        {"zone_count", jnum(static_cast<double>(mesh.zones.size()))},
        {"max_zones", jnum(static_cast<double>(kMaxRustZonesPerMesh))},
        {"zones", zones},
    });
}

MeshRustPlacement mesh_from_json(const std::string& mesh_id, const JsonValue& obj) {
    MeshRustPlacement m;
    m.mesh_id = mesh_id;
    if (!obj.is_object()) return m;
    read_bool(obj, "zones_only", m.zones_only);
    if (const JsonValue* arr = field(obj, "zones"); arr != nullptr && arr->is_array()) {
        for (const auto& item : *arr->a) {
            if (m.zones.size() >= kMaxRustZonesPerMesh) break;
            if (!item.is_object()) continue;
            RustZoneEntry z;
            apply_zone_patch(z, item);
            m.zones.push_back(std::move(z));
        }
    }
    return m;
}

WeatheringStore::WeatheringStore(fs::path root) : root_(std::move(root)) {}

fs::path WeatheringStore::global_path() const { return root_ / "global.json"; }
fs::path WeatheringStore::meshes_dir() const { return root_ / "meshes"; }
fs::path WeatheringStore::mesh_path(const std::string& mesh_id) const { return meshes_dir() / (mesh_id + ".json"); }

WeatheringGlobalConfig WeatheringStore::load_global() const {
    if (root_.empty()) return mem_global_;
    const auto text = read_text_file(global_path());
    if (!text) return mem_global_;
    const auto parsed = parse_json(*text);
    if (!parsed || !parsed->is_object()) return mem_global_;
    WeatheringGlobalConfig cfg;
    apply_global_patch(cfg, *parsed);
    return cfg;
}

bool WeatheringStore::save_global(WeatheringGlobalConfig cfg, std::string& err) {
    sanitize_global(cfg);
    mem_global_ = cfg;
    if (root_.empty()) return true;
    return write_text_file(global_path(), to_json(global_to_json(cfg)), err);
}

std::vector<std::string> WeatheringStore::list_meshes() const {
    std::vector<std::string> ids;
    if (root_.empty()) {
        for (const auto& m : mem_meshes_) ids.push_back(m.mesh_id);
        std::sort(ids.begin(), ids.end());
        return ids;
    }
    std::error_code ec;
    if (!fs::is_directory(meshes_dir(), ec)) return ids;
    for (const auto& entry : fs::directory_iterator(meshes_dir(), ec)) {
        if (!entry.is_regular_file()) continue;
        const fs::path p = entry.path();
        if (p.extension() != ".json") continue;
        const std::string stem = p.stem().u8string();
        if (is_valid_mesh_id(stem)) ids.push_back(stem);
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::optional<MeshRustPlacement> WeatheringStore::load_mesh(const std::string& mesh_id, std::string& err) const {
    if (!is_valid_mesh_id(mesh_id)) {
        err = "invalid mesh_id";
        return std::nullopt;
    }
    if (root_.empty()) {
        for (const auto& m : mem_meshes_) {
            if (m.mesh_id == mesh_id) return m;
        }
        err = "mesh not found";
        return std::nullopt;
    }
    const auto text = read_text_file(mesh_path(mesh_id));
    if (!text) {
        err = "mesh not found";
        return std::nullopt;
    }
    const auto parsed = parse_json(*text);
    if (!parsed || !parsed->is_object()) {
        err = "corrupt mesh weathering file";
        return std::nullopt;
    }
    return mesh_from_json(mesh_id, *parsed);
}

bool WeatheringStore::save_mesh(MeshRustPlacement mesh, std::string& err) {
    if (!is_valid_mesh_id(mesh.mesh_id)) {
        err = "invalid mesh_id";
        return false;
    }
    if (mesh.zones.size() > kMaxRustZonesPerMesh) {
        err = "exceeds max 8 rust zones per mesh";
        return false;
    }
    for (auto& z : mesh.zones) sanitize_zone(z);

    if (root_.empty()) {
        for (auto& existing : mem_meshes_) {
            if (existing.mesh_id == mesh.mesh_id) {
                existing = std::move(mesh);
                return true;
            }
        }
        mem_meshes_.push_back(std::move(mesh));
        return true;
    }
    return write_text_file(mesh_path(mesh.mesh_id), to_json(mesh_to_json(mesh)), err);
}

bool WeatheringStore::delete_mesh(const std::string& mesh_id, std::string& err) {
    if (!is_valid_mesh_id(mesh_id)) {
        err = "invalid mesh_id";
        return false;
    }
    if (root_.empty()) {
        const auto prev = mem_meshes_.size();
        mem_meshes_.erase(
            std::remove_if(mem_meshes_.begin(), mem_meshes_.end(),
                           [&](const MeshRustPlacement& m) { return m.mesh_id == mesh_id; }),
            mem_meshes_.end());
        if (mem_meshes_.size() == prev) {
            err = "mesh not found";
            return false;
        }
        return true;
    }
    std::error_code ec;
    const bool removed = fs::remove(mesh_path(mesh_id), ec);
    if (ec) {
        err = "failed to delete mesh: " + ec.message();
        return false;
    }
    if (!removed) {
        err = "mesh not found";
        return false;
    }
    return true;
}

bool WeatheringStore::add_zone(const std::string& mesh_id, RustZoneEntry zone,
                               MeshRustPlacement& out, std::string& err) {
    if (!is_valid_mesh_id(mesh_id)) {
        err = "invalid mesh_id";
        return false;
    }
    std::string ignore_err;
    auto loaded = load_mesh(mesh_id, ignore_err);
    MeshRustPlacement mesh = loaded ? std::move(*loaded) : MeshRustPlacement{mesh_id, false, {}};
    if (mesh.zones.size() >= kMaxRustZonesPerMesh) {
        err = "mesh already has the maximum of 8 rust zones";
        return false;
    }
    sanitize_zone(zone);
    mesh.zones.push_back(std::move(zone));
    if (!save_mesh(mesh, err)) return false;
    out = std::move(mesh);
    return true;
}

bool WeatheringStore::update_zone(const std::string& mesh_id, std::size_t index, const JsonValue& patch,
                                  MeshRustPlacement& out, std::string& err) {
    auto loaded = load_mesh(mesh_id, err);
    if (!loaded) return false;
    if (index >= loaded->zones.size()) {
        err = "zone index out of range";
        return false;
    }
    apply_zone_patch(loaded->zones[index], patch);
    if (!save_mesh(*loaded, err)) return false;
    out = std::move(*loaded);
    return true;
}

bool WeatheringStore::remove_zone(const std::string& mesh_id, std::size_t index,
                                  MeshRustPlacement& out, std::string& err) {
    auto loaded = load_mesh(mesh_id, err);
    if (!loaded) return false;
    if (index >= loaded->zones.size()) {
        err = "zone index out of range";
        return false;
    }
    loaded->zones.erase(loaded->zones.begin() + static_cast<std::ptrdiff_t>(index));
    if (!save_mesh(*loaded, err)) return false;
    out = std::move(*loaded);
    return true;
}

JsonValue WeatheringStore::export_pictor_ubo(const std::string& mesh_id) const {
    const WeatheringGlobalConfig g = load_global();
    std::string ignore_err;
    const auto mesh_opt = is_valid_mesh_id(mesh_id) ? load_mesh(mesh_id, ignore_err) : std::nullopt;
    const MeshRustPlacement mesh = mesh_opt ? *mesh_opt : MeshRustPlacement{mesh_id, false, {}};

    // WeatheringParams (set=1, binding=6, std140 = 112 B = 7 x vec4/uvec4)
    auto vec4 = [](double x, double y, double z, double w) {
        JsonValue a = JsonValue::make_array();
        a.push(jnum(x)); a.push(jnum(y)); a.push(jnum(z)); a.push(jnum(w));
        return a;
    };

    const unsigned flags = g.enabled ? 1u : 0u;
    JsonValue weathering_ubo = jobj({
        {"set", jnum(1)},
        {"binding", jnum(6)},
        {"std140_bytes", jnum(112)},
        {"dirtColorIntensity", vec4(g.dirt_color[0], g.dirt_color[1], g.dirt_color[2], g.dirt_intensity)},
        {"rustColorCoreIntensity", vec4(g.rust_color_core[0], g.rust_color_core[1], g.rust_color_core[2], g.rust_intensity)},
        {"rustColorEdgeMetal", vec4(g.rust_color_edge[0], g.rust_color_edge[1], g.rust_color_edge[2], g.rust_metallic_affinity)},
        {"scaleWarp", vec4(g.world_scale, g.dirt_streak_y, g.cloud_warp, g.bump_strength)},
        {"lodParams", vec4(g.lod_fade_start, g.lod_fade_end, g.cavity_up_bias, g.ground_splash_height)},
        {"rustQuality", vec4(g.rust_roughness_base, g.rust_grain_scale, g.rust_blister_contrast, g.rust_albedo_darken)},
        {"lodControl", vec4(0.0, static_cast<double>(g.max_lod), static_cast<double>(g.max_octaves), static_cast<double>(flags))},
    });

    // MeshRustZones (set=1, binding=7, std140 = 272 B = uvec4 + 8 x 2 vec4)
    JsonValue zones_arr = JsonValue::make_array();
    for (std::size_t i = 0; i < kMaxRustZonesPerMesh; ++i) {
        if (i < mesh.zones.size()) {
            const auto& z = mesh.zones[i];
            zones_arr.push(jobj({
                {"uvBounds", vec4(z.start_u, z.start_v, z.extent_u, z.extent_v)},
                {"zoneParams", vec4(z.intensity, z.roughness_texture, z.spread_softness, z.seed_offset)},
            }));
        } else {
            zones_arr.push(jobj({
                {"uvBounds", vec4(0.0, 0.0, 0.25, 0.25)},
                {"zoneParams", vec4(0.0, 0.75, 0.35, 0.0)},
            }));
        }
    }
    const unsigned zone_flags = mesh.zones_only ? 1u : 0u;
    JsonValue mesh_zones_ubo = jobj({
        {"set", jnum(1)},
        {"binding", jnum(7)},
        {"std140_bytes", jnum(272)},
        {"mesh_id", jstr(mesh.mesh_id)},
        {"zoneHeader", vec4(static_cast<double>(mesh.zones.size()),
                            static_cast<double>(hash_mesh_id(mesh.mesh_id)),
                            static_cast<double>(zone_flags),
                            0.0)},
        {"zones", zones_arr},
    });

    return jobj({
        {"schema", jstr("pictor.procedural_weathering.v1")},
        {"weathering_params", weathering_ubo},
        {"mesh_rust_zones", mesh_zones_ubo},
    });
}

} // namespace ergo::studio::plugins::weathering
