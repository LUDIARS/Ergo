#include "plugins/common/json_parse.h"
#include "plugins/weathering/weathering_plugin.h"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>

using namespace ergo::studio;
using namespace ergo::studio::plugins;
using namespace ergo::studio::plugins::weathering;

namespace {

net::HttpRequest make_req(const std::string& method, const std::string& body = {}) {
    net::HttpRequest r;
    r.method = method;
    r.body   = body;
    return r;
}

std::filesystem::path make_temp_dir(const std::string& suffix) {
    const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path dir =
        std::filesystem::temp_directory_path() / ("ergo_weathering_test_" + suffix + "_" + std::to_string(now));
    std::filesystem::create_directories(dir);
    return dir;
}

} // namespace

TEST(StudioWeathering, DataTableSchemasAreValidAndExposeDesignerKnobs) {
    const host::TableSchema mat = weathering_materials_table();
    EXPECT_EQ(host::check_schema(mat), "");
    EXPECT_NE(mat.column("rust_intensity"), nullptr);
    EXPECT_NE(mat.column("rust_roughness_base"), nullptr);
    EXPECT_NE(mat.column("rust_grain_scale"), nullptr);
    EXPECT_NE(mat.column("rust_blister_contrast"), nullptr);
    EXPECT_NE(mat.column("rust_albedo_darken"), nullptr);
    EXPECT_NE(mat.column("max_lod"), nullptr);

    const host::TableSchema zones = weathering_mesh_zones_table();
    EXPECT_EQ(host::check_schema(zones), "");
    EXPECT_NE(zones.column("mesh_id"), nullptr);
    EXPECT_NE(zones.column("start_u"), nullptr);
    EXPECT_NE(zones.column("start_v"), nullptr);
    EXPECT_NE(zones.column("extent_u"), nullptr);
    EXPECT_NE(zones.column("extent_v"), nullptr);
    EXPECT_NE(zones.column("intensity"), nullptr);
    EXPECT_NE(zones.column("roughness_texture"), nullptr);
}

TEST(StudioWeathering, GlobalRustQualityAndPresetsRoundTrip) {
    const auto dir = make_temp_dir("global");
    {
        WeatheringPlugin p{WeatheringStore(dir)};
        const auto r1 = p.handle(make_req("PUT", R"({
            "rust_intensity": 0.78,
            "rust_roughness_base": 0.92,
            "rust_grain_scale": 2.40,
            "rust_blister_contrast": 1.75,
            "rust_albedo_darken": 0.30,
            "lod_fade_start": 16.0,
            "lod_fade_end": 28.0
        })"), "/api/global");
        ASSERT_EQ(r1.status, 200);

        const auto g_resp = p.handle(make_req("GET"), "/api/global");
        ASSERT_EQ(g_resp.status, 200);
        const auto parsed = parse_json(g_resp.body);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_NEAR(field(*parsed, "rust_intensity")->as_number(), 0.78, 1e-6);
        EXPECT_NEAR(field(*parsed, "rust_roughness_base")->as_number(), 0.92, 1e-6);
        EXPECT_NEAR(field(*parsed, "rust_grain_scale")->as_number(), 2.40, 1e-6);
        EXPECT_NEAR(field(*parsed, "rust_blister_contrast")->as_number(), 1.75, 1e-6);
        EXPECT_NEAR(field(*parsed, "rust_albedo_darken")->as_number(), 0.30, 1e-6);
    }
    // Reload from disk in a new plugin instance
    {
        WeatheringPlugin p2{WeatheringStore(dir)};
        const auto g_resp = p2.handle(make_req("GET"), "/api/global");
        ASSERT_EQ(g_resp.status, 200);
        const auto parsed = parse_json(g_resp.body);
        ASSERT_TRUE(parsed.has_value());
        EXPECT_NEAR(field(*parsed, "rust_roughness_base")->as_number(), 0.92, 1e-6);

        const auto pre = p2.handle(make_req("POST"), "/api/presets/weathered_steel_rust");
        ASSERT_EQ(pre.status, 200);
        const auto pre_json = parse_json(pre.body);
        ASSERT_TRUE(pre_json.has_value());
        EXPECT_NEAR(field(*field(*pre_json, "global"), "rust_intensity")->as_number(), 0.72, 1e-6);

        EXPECT_EQ(p2.handle(make_req("POST"), "/api/presets/no_such_preset").status, 404);
    }
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}

TEST(StudioWeathering, PerMeshStartUvRustZonesAndPictorUboExport) {
    const auto dir = make_temp_dir("zones");
    WeatheringPlugin p{WeatheringStore(dir)};

    // Reject path traversal mesh IDs
    EXPECT_EQ(p.handle(make_req("POST", R"({"start_u":0.1,"start_v":0.2,"intensity":0.8})"),
                       "/api/meshes/../escape/zones").status, 400);

    // Put mesh with zones_only = true and 1 initial rust zone
    const auto put_res = p.handle(make_req("PUT", R"({
        "zones_only": true,
        "zones": [{
            "label": "shutter_bottom",
            "start_u": 0.15,
            "start_v": 0.02,
            "extent_u": 0.65,
            "extent_v": 0.18,
            "intensity": 0.85,
            "roughness_texture": 0.90,
            "spread_softness": 0.30,
            "seed_offset": 3.5
        }]
    })"), "/api/meshes/ZK-Q01_shutter");
    ASSERT_EQ(put_res.status, 200);

    // Add a second rust zone on the same mesh
    const auto add_res = p.handle(make_req("POST", R"({
        "label": "drain_pipe_joint",
        "start_u": 0.60,
        "start_v": 0.45,
        "extent_u": 0.22,
        "extent_v": 0.20,
        "intensity": 0.62,
        "roughness_texture": 0.78
    })"), "/api/meshes/ZK-Q01_shutter/zones");
    ASSERT_EQ(add_res.status, 200);

    // Patch zone 1's start UV and intensity
    const auto patch_res = p.handle(make_req("PUT", R"({
        "start_u": 0.64,
        "start_v": 0.48,
        "intensity": 0.74
    })"), "/api/meshes/ZK-Q01_shutter/zones/1");
    ASSERT_EQ(patch_res.status, 200);

    // Export Pictor std140 UBO payload
    const auto ubo_res = p.handle(make_req("GET"), "/api/meshes/ZK-Q01_shutter/pictor-ubo");
    ASSERT_EQ(ubo_res.status, 200);
    const auto ubo = parse_json(ubo_res.body);
    ASSERT_TRUE(ubo.has_value());

    const JsonValue* wp = field(*ubo, "weathering_params");
    ASSERT_NE(wp, nullptr);
    EXPECT_EQ(field(*wp, "set")->as_number(), 1.0);
    EXPECT_EQ(field(*wp, "binding")->as_number(), 6.0);
    EXPECT_EQ(field(*wp, "std140_bytes")->as_number(), 112.0);

    const JsonValue* mz = field(*ubo, "mesh_rust_zones");
    ASSERT_NE(mz, nullptr);
    EXPECT_EQ(field(*mz, "set")->as_number(), 1.0);
    EXPECT_EQ(field(*mz, "binding")->as_number(), 7.0);
    EXPECT_EQ(field(*mz, "std140_bytes")->as_number(), 272.0);
    const auto& hdr = *field(*mz, "zoneHeader")->a;
    EXPECT_EQ(hdr[0].as_number(), 2.0); // zone_count == 2
    EXPECT_EQ(hdr[2].as_number(), 1.0); // zones_only flag == 1

    const auto& zones = *field(*mz, "zones")->a;
    ASSERT_EQ(zones.size(), kMaxRustZonesPerMesh);
    const auto& z0_uv = *field(zones[0], "uvBounds")->a;
    const auto& z0_pr = *field(zones[0], "zoneParams")->a;
    EXPECT_NEAR(z0_uv[0].as_number(), 0.15, 1e-6);
    EXPECT_NEAR(z0_uv[1].as_number(), 0.02, 1e-6);
    EXPECT_NEAR(z0_pr[0].as_number(), 0.85, 1e-6);
    EXPECT_NEAR(z0_pr[1].as_number(), 0.90, 1e-6);

    const auto& z1_uv = *field(zones[1], "uvBounds")->a;
    const auto& z1_pr = *field(zones[1], "zoneParams")->a;
    EXPECT_NEAR(z1_uv[0].as_number(), 0.64, 1e-6);
    EXPECT_NEAR(z1_uv[1].as_number(), 0.48, 1e-6);
    EXPECT_NEAR(z1_pr[0].as_number(), 0.74, 1e-6);

    // Fill remaining 6 slots to reach cap 8, then verify 9th is rejected
    for (int i = 0; i < 6; ++i) {
        EXPECT_EQ(p.handle(make_req("POST", R"({"start_u":0.1,"start_v":0.1,"intensity":0.5})"),
                           "/api/meshes/ZK-Q01_shutter/zones").status, 200);
    }
    EXPECT_EQ(p.handle(make_req("POST", R"({"start_u":0.1,"start_v":0.1,"intensity":0.5})"),
                       "/api/meshes/ZK-Q01_shutter/zones").status, 400);

    // Delete a zone and verify count drops to 7
    const auto del_res = p.handle(make_req("DELETE"), "/api/meshes/ZK-Q01_shutter/zones/0");
    ASSERT_EQ(del_res.status, 200);
    const auto del_json = parse_json(del_res.body);
    ASSERT_TRUE(del_json.has_value());
    EXPECT_EQ(field(*field(*del_json, "mesh"), "zone_count")->as_number(), 7.0);

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}
