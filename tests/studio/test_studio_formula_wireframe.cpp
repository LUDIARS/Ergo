// Formula wireframe / Eigenloft (tools/studio/plugins/asset_import/
// formula_wireframe.h). Pure CPU: these run without Pictor/Vulkan, unlike
// the asset-import tests. Scenes are assembled here (normalized space,
// model_height in metres) so no model assets live in the repo.
#include "plugins/asset_import/formula_wireframe.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <vector>

namespace ergo::studio::plugins::asset_import {
namespace {

constexpr double kPi = 3.14159265358979323846;

void add_triangle(std::vector<PreviewVertex>& vertices,
                  std::array<float, 3> a, std::array<float, 3> b,
                  std::array<float, 3> c) {
    for (const auto& p : {a, b, c}) {
        PreviewVertex vertex;
        vertex.position[0] = p[0];
        vertex.position[1] = p[1];
        vertex.position[2] = p[2];
        vertices.push_back(vertex);
    }
}

void add_quad(std::vector<PreviewVertex>& vertices,
              std::array<float, 3> a, std::array<float, 3> b,
              std::array<float, 3> c, std::array<float, 3> d) {
    add_triangle(vertices, a, b, c);
    add_triangle(vertices, a, c, d);
}

// One material with a line colour, one draw covering every vertex.
PreviewScene make_scene(std::vector<PreviewVertex> vertices, float model_height) {
    PreviewScene scene;
    PreviewMaterial material;
    material.base[0] = 0.8f;
    material.base[1] = 0.2f;
    material.base[2] = 0.2f;
    material.line[0] = 0.1f;
    material.line[1] = 0.1f;
    material.line[2] = 0.4f;
    material.has_line = true;
    scene.materials.push_back(material);
    PreviewDraw draw;
    draw.first = 0;
    draw.count = static_cast<uint32_t>(vertices.size());
    draw.material = 0;
    scene.draws.push_back(draw);
    scene.vertices = std::move(vertices);
    scene.model_height = model_height;
    scene.radius = 0.6f;
    return scene;
}

// Closed cylinder, radius r (normalized), y in [0, 1], capped.
PreviewScene make_cylinder(float r, int segments, float model_height) {
    std::vector<PreviewVertex> vertices;
    auto point = [&](int i, float y) {
        const double a = 2.0 * kPi * i / segments;
        return std::array<float, 3>{static_cast<float>(r * std::cos(a)), y,
                                    static_cast<float>(r * std::sin(a))};
    };
    for (int i = 0; i < segments; ++i) {
        add_quad(vertices, point(i, 0), point(i + 1, 0), point(i + 1, 1),
                 point(i, 1));
        add_triangle(vertices, {0, 0, 0}, point(i + 1, 0), point(i, 0));
        add_triangle(vertices, {0, 1, 0}, point(i, 1), point(i + 1, 1));
    }
    return make_scene(std::move(vertices), model_height);
}

// Box frustum: square cross-section, half-extent bottom -> top, y in [0,1].
PreviewScene make_frustum(float bottom, float top, float model_height) {
    std::vector<PreviewVertex> vertices;
    auto corner = [](float half, float y, int i) {
        const float sx = (i == 1 || i == 2) ? half : -half;
        const float sz = (i >= 2) ? half : -half;
        return std::array<float, 3>{sx, y, sz};
    };
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4;
        add_quad(vertices, corner(bottom, 0, i), corner(bottom, 0, j),
                 corner(top, 1, j), corner(top, 1, i));
    }
    add_quad(vertices, corner(bottom, 0, 0), corner(bottom, 0, 3),
             corner(bottom, 0, 2), corner(bottom, 0, 1));
    add_quad(vertices, corner(top, 1, 0), corner(top, 1, 1),
             corner(top, 1, 2), corner(top, 1, 3));
    return make_scene(std::move(vertices), model_height);
}

// Open half-cylinder shell (no caps, half the circumference): every slice
// contour is open with a wide endpoint gap.
PreviewScene make_open_shell(float r, int segments, float model_height) {
    std::vector<PreviewVertex> vertices;
    auto point = [&](int i, float y) {
        const double a = kPi * i / segments;
        return std::array<float, 3>{static_cast<float>(r * std::cos(a)), y,
                                    static_cast<float>(r * std::sin(a))};
    };
    for (int i = 0; i < segments; ++i)
        add_quad(vertices, point(i, 0), point(i + 1, 0), point(i + 1, 1),
                 point(i, 1));
    return make_scene(std::move(vertices), model_height);
}

TEST(FormulaWireframe, CylinderFoldsToOneLobe) {
    // r = 0.1 normalized at 1.6 m model height = 0.16 m radius.
    const PreviewScene scene = make_cylinder(0.1f, 128, 1.6f);
    const FormulaWireframe fw = build_formula_wireframe(scene);
    const auto& stats = fw.stats;
    EXPECT_EQ(stats.part_count, 1u);
    EXPECT_EQ(stats.parts_with_lobes, 1u);
    EXPECT_EQ(stats.lobe_count, 1u);
    EXPECT_EQ(stats.open_contours, 0u);
    EXPECT_GT(stats.closed_contours, 400u);  // ~1.6 m / 3 mm slices
    // A constant contour needs no PCA modes: mean (42) + 2 knots + colour.
    EXPECT_LE(stats.parameter_count, 60u);
    EXPECT_EQ(stats.parameter_bytes_f32, stats.parameter_count * 4);
    EXPECT_LT(stats.contour_rms_m, 0.0005);  // circle: EFD is near-exact
    // Segments: 64-point ring per knot + 8 longitudinal lines between rings.
    EXPECT_EQ(stats.segment_count,
              stats.knot_count * 64 + (stats.knot_count - 1) * 8);
    EXPECT_EQ(fw.vertices.size(), stats.segment_count * 2);
    // Vertices stay in normalized space, coloured with the line colour.
    float max_radius = 0;
    for (const FormulaLineVertex& v : fw.vertices) {
        max_radius = std::max(
            max_radius, std::sqrt(v.position[0] * v.position[0]
                                  + v.position[2] * v.position[2]));
        EXPECT_GE(v.position[1], -0.01f);
        EXPECT_LE(v.position[1], 1.01f);
        EXPECT_FLOAT_EQ(v.color[0], 0.1f);
        EXPECT_FLOAT_EQ(v.color[2], 0.4f);
    }
    EXPECT_NEAR(max_radius, 0.1f, 0.005f);
}

TEST(FormulaWireframe, FrustumNeedsModesButStaysCompact) {
    const PreviewScene scene = make_frustum(0.15f, 0.05f, 1.6f);
    const FormulaWireframe fw = build_formula_wireframe(scene);
    const auto& stats = fw.stats;
    EXPECT_EQ(stats.lobe_count, 1u);
    EXPECT_EQ(stats.open_contours, 0u);
    // Scaling rectangle: PCA modes + (raised) harmonics, still O(100) reals
    // for a shape whose slices number in the hundreds.
    EXPECT_GT(stats.parameter_count, 60u);
    EXPECT_LT(stats.parameter_count, 300u);
    // Sharp corners are where EFD truncation shows; RMS stays millimetric.
    EXPECT_LT(stats.contour_rms_m, 0.01);
    EXPECT_EQ(fw.vertices.size(), stats.segment_count * 2);
}

TEST(FormulaWireframe, OpenContoursAreExcludedAndCounted) {
    const PreviewScene scene = make_open_shell(0.1f, 64, 1.6f);
    const FormulaWireframe fw = build_formula_wireframe(scene);
    const auto& stats = fw.stats;
    EXPECT_GT(stats.open_contours, 400u);
    EXPECT_EQ(stats.lobe_count, 0u);
    EXPECT_EQ(stats.parts_with_lobes, 0u);
    EXPECT_EQ(stats.segment_count, 0u);
    EXPECT_TRUE(fw.vertices.empty());
    ASSERT_EQ(stats.parts.size(), 1u);
    EXPECT_GT(stats.parts[0].open_length_fraction, 0.99);
    // Only the per-part colour is counted for a fully open part.
    EXPECT_EQ(stats.parameter_count, 3u);
}

TEST(FormulaWireframe, EmptyAndDegenerateScenesAreSafe) {
    const PreviewScene empty;
    const FormulaWireframe fw = build_formula_wireframe(empty);
    EXPECT_EQ(fw.stats.parameter_count, 0u);
    EXPECT_EQ(fw.stats.segment_count, 0u);
    EXPECT_TRUE(fw.vertices.empty());

    // A single flat triangle: no closed contour at any slice.
    std::vector<PreviewVertex> vertices;
    add_triangle(vertices, {0, 0, 0}, {0.1f, 0.5f, 0}, {-0.1f, 0.5f, 0});
    const FormulaWireframe flat =
        build_formula_wireframe(make_scene(std::move(vertices), 1.6f));
    EXPECT_EQ(flat.stats.lobe_count, 0u);
    EXPECT_TRUE(flat.vertices.empty());
}

TEST(FormulaWireframe, CoarserDyScansFewerSlices) {
    const PreviewScene scene = make_cylinder(0.1f, 64, 1.6f);
    const FormulaWireframe fine = build_formula_wireframe(scene);
    FormulaWireframeParams coarse;
    coarse.dy_m = 0.012;
    const FormulaWireframe coarse_fw = build_formula_wireframe(scene, coarse);
    EXPECT_LT(coarse_fw.stats.slice_count, fine.stats.slice_count / 2);
    EXPECT_EQ(coarse_fw.stats.lobe_count, 1u);
    EXPECT_DOUBLE_EQ(coarse_fw.stats.dy_m, 0.012);
}

TEST(FormulaWireframe, BaseColourWhenNoLineColour) {
    PreviewScene scene = make_cylinder(0.1f, 64, 1.6f);
    scene.materials[0].has_line = false;
    const FormulaWireframe fw = build_formula_wireframe(scene);
    ASSERT_FALSE(fw.vertices.empty());
    EXPECT_FLOAT_EQ(fw.vertices[0].color[0], 0.8f);
    EXPECT_FLOAT_EQ(fw.vertices[0].color[1], 0.2f);
}

} // namespace
} // namespace ergo::studio::plugins::asset_import
