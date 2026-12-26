#include "weathering_plugin.h"

#include "../common/json_parse.h"

#include <cstdlib>
#include <filesystem>

namespace ergo::studio::plugins::weathering {
namespace fs = std::filesystem;

namespace {

net::HttpResponse fail(int status, const std::string& err) {
    return json_response(status, jobj({{"ok", jbool(false)}, {"err", jstr(err)}}));
}

std::optional<std::size_t> parse_index(const std::string& s) {
    if (s.empty()) return std::nullopt;
    for (unsigned char c : s) {
        if (c < '0' || c > '9') return std::nullopt;
    }
    char* end = nullptr;
    unsigned long v = std::strtoul(s.c_str(), &end, 10);
    if (end == nullptr || *end != '\0') return std::nullopt;
    return static_cast<std::size_t>(v);
}

host::TableColumn num_col(const std::string& name, double lo, double hi, double def,
                          const std::string& unit, const std::string& bind, const std::string& desc) {
    host::TableColumn c;
    c.name          = name;
    c.type          = host::ColumnType::number;
    c.min           = lo;
    c.max           = hi;
    c.default_value = jnum(def);
    c.unit          = unit;
    c.bind          = bind;
    c.description   = desc;
    return c;
}

host::TableColumn int_col(const std::string& name, int lo, int hi, int def,
                          const std::string& bind, const std::string& desc) {
    host::TableColumn c;
    c.name          = name;
    c.type          = host::ColumnType::integer;
    c.min           = static_cast<double>(lo);
    c.max           = static_cast<double>(hi);
    c.default_value = jnum(static_cast<double>(def));
    c.bind          = bind;
    c.description   = desc;
    return c;
}

} // namespace

host::TableSchema weathering_materials_table() {
    host::TableSchema t;
    t.id          = "weathering.materials";
    t.title       = "汚れ・サビ質感";
    t.key         = "material_id";
    t.description = "プロシージャル汚れ・サビの度合い・質感・近景LODフェードをマテリアル別に調整する。";
    t.columns = {
        num_col("dirt_intensity",        0.0,   1.0,  0.50, "",  "weathering.{key}.dirt_intensity",        "汚れの強さ"),
        num_col("rust_intensity",        0.0,   1.0,  0.45, "",  "weathering.{key}.rust_intensity",        "サビの度合い"),
        num_col("rust_roughness_base",   0.35,  0.98, 0.84, "",  "weathering.{key}.rust_roughness_base",   "サビのマット・ザラつき粗さ"),
        num_col("rust_grain_scale",      0.40,  6.00, 1.45, "x", "weathering.{key}.rust_grain_scale",      "サビ粒・孔食の細かさ"),
        num_col("rust_blister_contrast", 0.40,  2.50, 1.00, "x", "weathering.{key}.rust_blister_contrast", "サビの膨れ・輪郭コントラスト"),
        num_col("rust_albedo_darken",    0.00,  0.85, 0.00, "",  "weathering.{key}.rust_albedo_darken",    "経年暗化シフト"),
        num_col("rust_metallic_affinity",0.0,   1.0,  0.80, "",  "weathering.{key}.rust_metallic_affinity","金属へのサビ吸着度"),
        num_col("world_scale",           0.05, 10.0,  0.90, "m", "weathering.{key}.world_scale",           "雲状ノイズの空間スケール"),
        num_col("bump_strength",         0.0,   1.0,  0.30, "",  "weathering.{key}.bump_strength",         "微細凹凸(法線摂動)の強さ"),
        num_col("lod_fade_start",        0.0,  200.0, 18.0, "m", "weathering.{key}.lod_fade_start",        "近景フェード開始距離"),
        num_col("lod_fade_end",          0.1,  300.0, 30.0, "m", "weathering.{key}.lod_fade_end",          "描画打ち切り距離"),
        int_col("max_lod",               0,     3,    0,         "weathering.{key}.max_lod",               "評価する最大LOD (0=近景LOD0のみ)"),
        int_col("max_octaves",           1,     4,    4,         "weathering.{key}.max_octaves",           "FBMノイズの最大オクターブ数"),
    };
    return t;
}

host::TableSchema weathering_mesh_zones_table() {
    host::TableSchema t;
    t.id          = "weathering.mesh_rust_zones";
    t.title       = "メッシュ別サビ配置(UV)";
    t.key         = "zone_id";
    t.description = "メッシュ単位でサビを置く場所ごとに開始UV(start_u/start_v)・範囲・度合い・質感を指定する。";

    host::TableColumn mesh_col;
    mesh_col.name        = "mesh_id";
    mesh_col.type        = host::ColumnType::text;
    mesh_col.required    = true;
    mesh_col.description = "対象メッシュID";

    host::TableColumn label_col;
    label_col.name        = "label";
    label_col.type        = host::ColumnType::text;
    label_col.description = "配置場所メモ (例: pipe_joint_lower)";

    host::TableColumn zones_only_col;
    zones_only_col.name          = "zones_only";
    zones_only_col.type          = host::ColumnType::boolean;
    zones_only_col.default_value = jbool(false);
    zones_only_col.description   = "trueで指定ゾーン内のみにサビを限定";

    t.columns = {
        std::move(mesh_col),
        int_col("slot", 0, static_cast<int>(kMaxRustZonesPerMesh - 1), 0, "", "メッシュ内ゾーンスロット (0..7)"),
        std::move(label_col),
        num_col("start_u",           -16.0, 16.0, 0.00, "uv", "weathering.zone.{key}.start_u",           "開始UV (U座標)"),
        num_col("start_v",           -16.0, 16.0, 0.00, "uv", "weathering.zone.{key}.start_v",           "開始UV (V座標)"),
        num_col("extent_u",           0.01, 16.0, 0.25, "uv", "weathering.zone.{key}.extent_u",          "UV広がり幅 (U)"),
        num_col("extent_v",           0.01, 16.0, 0.25, "uv", "weathering.zone.{key}.extent_v",          "UV広がり高さ (V)"),
        num_col("intensity",          0.0,   1.0, 0.70, "",   "weathering.zone.{key}.intensity",         "この場所のサビ度合い"),
        num_col("roughness_texture",  0.0,   1.0, 0.82, "",   "weathering.zone.{key}.roughness_texture", "この場所のサビ質感・ザラつき"),
        num_col("spread_softness",    0.02,  1.0, 0.35, "",   "weathering.zone.{key}.spread_softness",   "境界のにじみ幅"),
        num_col("seed_offset",     -1000.0,1000.0,0.00, "",   "weathering.zone.{key}.seed_offset",       "雲ノイズのシードずらし"),
        std::move(zones_only_col),
    };
    return t;
}

std::vector<host::TableSchema> WeatheringPlugin::tables() const {
    return {weathering_materials_table(), weathering_mesh_zones_table()};
}

WeatheringPlugin::WeatheringPlugin(WeatheringStore store, host::LogFn log)
    : info_{"weathering",
            "\xE6\xB1\x9A\xE3\x82\x8C\xE3\x83\xBB\xE3\x82\xB5\xE3\x83\x93\xE8\xAA\xBF\xE6\x95\xB4", // 汚れ・サビ調整
            "\xE3\x83\x97\xE3\x83\xAD\xE3\x82\xB7\xE3\x83\xBC\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xAB\xE6\xB1\x9A\xE3\x82\x8C\xE3\x83\xBB\xE3\x82\xB5\xE3\x83\x93\xE3\x81\xAE\xE8\xB3\xAA\xE6\x84\x9F\xE3\x83\xBB\xE5\xBA\xA6\xE5\x90\x88\xE3\x81\x84\xE3\x81\xA8\xE3\x83\xA1\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5\xE5\x8D\x98\xE4\xBD\x8D\xE3\x81\xAE\xE9\x96\x8B\xE5\xA7\x8BUV\xE9\x85\x8D\xE7\xBD\xAE\xE3\x82\xBE\xE3\x83\xBC\xE3\x83\xB3\xE3\x82\x92\xE8\xAA\xBF\xE6\x95\xB4\xE3\x81\x99\xE3\x82\x8B\xE3\x80\x82",
            "\xF0\x9F\xA7\xB1"},
      store_(std::move(store)),
      log_(std::move(log)) {}

JsonValue WeatheringPlugin::snapshot() const {
    const auto meshes = store_.list_meshes();
    return jobj({
        {"ok", jbool(true)},
        {"root_dir", jstr(store_.root_dir().u8string())},
        {"mesh_count", jnum(static_cast<double>(meshes.size()))},
        {"max_zones_per_mesh", jnum(static_cast<double>(kMaxRustZonesPerMesh))},
    });
}

net::HttpResponse WeatheringPlugin::handle(const net::HttpRequest& req, const std::string& sub_path) {
    const std::size_t q = sub_path.find('?');
    const std::string path = sub_path.substr(0, q);

    if (path == "/api/health" && req.method == "GET") {
        return json_response(200, snapshot());
    }
    if (path == "/api/global" && req.method == "GET") {
        return json_response(200, global_to_json(store_.load_global()));
    }
    if (path == "/api/global" && (req.method == "PUT" || req.method == "POST")) {
        return patch_global(req);
    }
    if (path == "/api/presets" && req.method == "GET") {
        JsonValue arr = JsonValue::make_array();
        for (const auto& name : preset_names()) arr.push(jstr(name));
        return json_response(200, jobj({{"presets", arr}}));
    }
    const std::string preset_prefix = "/api/presets/";
    if (path.rfind(preset_prefix, 0) == 0 && req.method == "POST") {
        return apply_preset(path.substr(preset_prefix.size()));
    }
    if (path == "/api/meshes" && req.method == "GET") {
        return list_meshes();
    }

    const std::string mesh_prefix = "/api/meshes/";
    if (path.rfind(mesh_prefix, 0) == 0) {
        const std::string rest = path.substr(mesh_prefix.size());
        const std::size_t slash1 = rest.find('/');
        if (slash1 == std::string::npos) {
            const std::string mesh_id = rest;
            if (!is_valid_mesh_id(mesh_id)) return fail(400, "invalid mesh_id");
            if (req.method == "GET") {
                std::string err;
                const auto m = store_.load_mesh(mesh_id, err);
                if (!m) return fail(404, err);
                return json_response(200, mesh_to_json(*m));
            }
            if (req.method == "PUT" || req.method == "POST") {
                return put_mesh(mesh_id, req);
            }
            if (req.method == "DELETE") {
                std::string err;
                if (!store_.delete_mesh(mesh_id, err)) return fail(404, err);
                return json_response(200, jobj({{"ok", jbool(true)}, {"mesh_id", jstr(mesh_id)}}));
            }
            return fail(405, "method not allowed");
        }

        const std::string mesh_id = rest.substr(0, slash1);
        const std::string tail    = rest.substr(slash1 + 1);
        if (!is_valid_mesh_id(mesh_id)) return fail(400, "invalid mesh_id");

        if (tail == "pictor-ubo" && req.method == "GET") {
            return json_response(200, store_.export_pictor_ubo(mesh_id));
        }
        if (tail == "zones" && req.method == "POST") {
            return add_zone(mesh_id, req);
        }
        const std::string zones_prefix = "zones/";
        if (tail.rfind(zones_prefix, 0) == 0) {
            const auto idx = parse_index(tail.substr(zones_prefix.size()));
            if (!idx) return fail(400, "zone index must be a non-negative integer");
            if (req.method == "PUT" || req.method == "POST") return update_zone(mesh_id, *idx, req);
            if (req.method == "DELETE") return delete_zone(mesh_id, *idx);
            return fail(405, "method not allowed");
        }
    }

    return fail(404, "not found");
}

net::HttpResponse WeatheringPlugin::patch_global(const net::HttpRequest& req) {
    const auto body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    WeatheringGlobalConfig cfg = store_.load_global();
    apply_global_patch(cfg, *body);
    std::string err;
    if (!store_.save_global(cfg, err)) return fail(500, err);
    if (log_) log_("info", "[weathering] global config updated");
    return json_response(200, jobj({{"ok", jbool(true)}, {"global", global_to_json(cfg)}}));
}

net::HttpResponse WeatheringPlugin::apply_preset(const std::string& name) {
    const auto preset = preset_by_name(name);
    if (!preset) return fail(404, "unknown preset: " + name);
    std::string err;
    if (!store_.save_global(*preset, err)) return fail(500, err);
    if (log_) log_("info", "[weathering] preset applied: " + name);
    return json_response(200, jobj({{"ok", jbool(true)}, {"preset", jstr(name)}, {"global", global_to_json(*preset)}}));
}

net::HttpResponse WeatheringPlugin::list_meshes() const {
    JsonValue list = JsonValue::make_array();
    for (const auto& mesh_id : store_.list_meshes()) {
        std::string ignore_err;
        if (const auto m = store_.load_mesh(mesh_id, ignore_err)) {
            list.push(jobj({
                {"mesh_id", jstr(m->mesh_id)},
                {"zone_count", jnum(static_cast<double>(m->zones.size()))},
                {"zones_only", jbool(m->zones_only)},
            }));
        }
    }
    return json_response(200, jobj({{"meshes", list}}));
}

net::HttpResponse WeatheringPlugin::put_mesh(const std::string& mesh_id, const net::HttpRequest& req) {
    const auto body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    if (const JsonValue* arr = field(*body, "zones"); arr != nullptr && arr->is_array()
        && arr->a->size() > kMaxRustZonesPerMesh) {
        return fail(400, "exceeds max 8 rust zones per mesh");
    }
    MeshRustPlacement mesh = mesh_from_json(mesh_id, *body);
    std::string err;
    if (!store_.save_mesh(mesh, err)) return fail(400, err);
    if (log_) log_("info", "[weathering] mesh saved: " + mesh_id);
    return json_response(200, jobj({{"ok", jbool(true)}, {"mesh", mesh_to_json(mesh)}}));
}

net::HttpResponse WeatheringPlugin::add_zone(const std::string& mesh_id, const net::HttpRequest& req) {
    const auto body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    RustZoneEntry zone;
    apply_zone_patch(zone, *body);
    MeshRustPlacement out;
    std::string err;
    if (!store_.add_zone(mesh_id, std::move(zone), out, err)) return fail(400, err);
    if (log_) log_("info", "[weathering] zone added to mesh: " + mesh_id);
    return json_response(200, jobj({{"ok", jbool(true)}, {"mesh", mesh_to_json(out)}}));
}

net::HttpResponse WeatheringPlugin::update_zone(const std::string& mesh_id, std::size_t index,
                                                const net::HttpRequest& req) {
    const auto body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    MeshRustPlacement out;
    std::string err;
    if (!store_.update_zone(mesh_id, index, *body, out, err)) {
        return fail(err == "mesh not found" || err == "zone index out of range" ? 404 : 400, err);
    }
    return json_response(200, jobj({{"ok", jbool(true)}, {"mesh", mesh_to_json(out)}}));
}

net::HttpResponse WeatheringPlugin::delete_zone(const std::string& mesh_id, std::size_t index) {
    MeshRustPlacement out;
    std::string err;
    if (!store_.remove_zone(mesh_id, index, out, err)) {
        return fail(err == "mesh not found" || err == "zone index out of range" ? 404 : 400, err);
    }
    return json_response(200, jobj({{"ok", jbool(true)}, {"mesh", mesh_to_json(out)}}));
}

std::unique_ptr<host::IPlugin> make_weathering_plugin(const studio::StudioConfig& cfg, const host::LogFn& log) {
    const fs::path home = cfg.home.empty() ? fs::path() : fs::u8path(cfg.home);
    WeatheringStore store(home.empty() ? fs::path() : home / "weathering");
    return std::make_unique<WeatheringPlugin>(std::move(store), log);
}

} // namespace ergo::studio::plugins::weathering
