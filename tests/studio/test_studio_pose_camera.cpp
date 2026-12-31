// Pose camera logic (tools/studio/plugins/asset_import/pose_camera.h).
// Pure CPU: these run without Pictor/Vulkan, unlike the asset-import tests.
#include "plugins/asset_import/pose_camera.h"

#include <gtest/gtest.h>

#include <string>

namespace ergo::studio::plugins::asset_import {
namespace {

TEST(PoseCamera, WeightsFollowCameraDirection) {
    const auto front = pose_weights_for(0, 5);
    EXPECT_GT(front.front, 0.9f);
    EXPECT_LT(front.side, 0.05f);
    const auto low = pose_weights_for(-18, -27);
    EXPECT_GT(low.low, 0.9f);
    EXPECT_EQ(low.twist_sign, -1.0f);
    const auto high = pose_weights_for(20, 38);
    EXPECT_GT(high.high, 0.9f);
    const auto side = pose_weights_for(90, 4);
    EXPECT_GT(side.side, 0.9f);
    EXPECT_EQ(side.twist_sign, 1.0f);
    const auto back = pose_weights_for(180, 10);
    EXPECT_LT(back.front, 0.05f);
    EXPECT_LT(back.side, 0.05f);
}

TEST(PoseCamera, PresetsResolveAndApply) {
    PoseCameraState state;
    const auto* low = find_pose_preset("low");
    ASSERT_NE(low, nullptr);
    apply_pose_preset(state, *low);
    EXPECT_LT(state.elevation_deg, 0);
    EXPECT_GT(state.fov_deg, 50);
    const auto* side = find_pose_preset("side");
    ASSERT_NE(side, nullptr);
    EXPECT_LT(side->fov_deg, low->fov_deg); // profile is telephoto, low shot is wide
    EXPECT_EQ(find_pose_preset("nope"), nullptr);
}

TEST(PoseCamera, DeformationDirections) {
    // Low angle: the head ends up higher than undeformed (legs stretch).
    const auto low = pose_weights_for(-18, -27);
    const auto stretched = pose_deform_cpu({0, 1, 0}, low, 1, false, 0);
    EXPECT_GT(stretched[1], 1.1f);
    // High angle: body compresses, head widens.
    const auto high = pose_weights_for(20, 38);
    const auto compressed = pose_deform_cpu({0, 0.6f, 0}, high, 1, false, 0);
    EXPECT_LT(compressed[1], 0.6f);
    const auto head = pose_deform_cpu({0.1f, 0.95f, 0}, high, 1, false, 0);
    EXPECT_GT(head[0], 0.11f);
    // Side: the head turns toward the camera (+X when azimuth is +90).
    const auto side = pose_weights_for(90, 4);
    const auto turned = pose_deform_cpu({0, 0.95f, 0.1f}, side, 1, false, 0);
    EXPECT_GT(turned[0], 0.03f);
    // Front: shoulders widen, hip shifts against the chest.
    const auto front = pose_weights_for(0, 5);
    const auto shoulder = pose_deform_cpu({0.2f, 0.8f, 0}, front, 1, false, 0);
    EXPECT_GT(shoulder[0], 0.20f); // widened, net of the contrapposto shift
    const auto hip = pose_deform_cpu({0, 0.52f, 0}, front, 1, false, 0);
    const auto chest = pose_deform_cpu({0, 0.72f, 0}, front, 1, false, 0);
    EXPECT_GT(hip[0], 0);
    EXPECT_LT(chest[0], hip[0]);
    // Amount 0 and neutral frames are exact no-ops.
    const auto still = pose_deform_cpu({0.1f, 0.5f, 0.1f}, low, 0, false, 0);
    EXPECT_EQ(still[0], 0.1f);
    EXPECT_EQ(still[1], 0.5f);
    PoseCameraState state;
    state.weights = low;
    EXPECT_EQ(make_pose_frame(state, 0.6f, 1, 0, true).pose0[0], 0);
    EXPECT_EQ(make_pose_frame(state, 0.6f, 1, 0).pose0[0], state.amount);
}

TEST(PreviewDisplayMode, ParseIdNameAndCycle) {
    EXPECT_EQ(parse_preview_display_mode("cel"), PreviewDisplayMode::Cel);
    EXPECT_EQ(parse_preview_display_mode("wire"), PreviewDisplayMode::Wireframe);
    EXPECT_EQ(parse_preview_display_mode("celwire"), PreviewDisplayMode::CelWireframe);
    EXPECT_EQ(parse_preview_display_mode("formula"),
              PreviewDisplayMode::FormulaWireframe);
    EXPECT_EQ(parse_preview_display_mode(""), std::nullopt);
    EXPECT_EQ(parse_preview_display_mode(nullptr), std::nullopt);
    for (const auto mode : {PreviewDisplayMode::Cel, PreviewDisplayMode::Wireframe,
                            PreviewDisplayMode::CelWireframe,
                            PreviewDisplayMode::FormulaWireframe})
        EXPECT_EQ(parse_preview_display_mode(preview_display_mode_id(mode)), mode);
    EXPECT_EQ(std::string(preview_display_mode_name(PreviewDisplayMode::Wireframe)),
              "ワイヤーフレーム");
    EXPECT_EQ(next_preview_display_mode(PreviewDisplayMode::Cel),
              PreviewDisplayMode::Wireframe);
    EXPECT_EQ(next_preview_display_mode(PreviewDisplayMode::Wireframe),
              PreviewDisplayMode::CelWireframe);
    EXPECT_EQ(next_preview_display_mode(PreviewDisplayMode::CelWireframe),
              PreviewDisplayMode::FormulaWireframe);
    EXPECT_EQ(next_preview_display_mode(PreviewDisplayMode::FormulaWireframe),
              PreviewDisplayMode::Cel);
}

TEST(PreviewDisplayMode, QueryResolutionAndPasses) {
    EXPECT_EQ(preview_display_mode_from_query("celwire", ""), PreviewDisplayMode::CelWireframe);
    EXPECT_EQ(preview_display_mode_from_query("formula", ""), PreviewDisplayMode::FormulaWireframe);
    EXPECT_EQ(preview_display_mode_from_query("formula", "0"), PreviewDisplayMode::FormulaWireframe);
    EXPECT_EQ(preview_display_mode_from_query("", "1"), PreviewDisplayMode::Wireframe);
    EXPECT_EQ(preview_display_mode_from_query("", "0"), PreviewDisplayMode::Cel);
    // A valid mode wins over the compat wire flag; junk means unspecified.
    EXPECT_EQ(preview_display_mode_from_query("cel", "1"), PreviewDisplayMode::Cel);
    EXPECT_EQ(preview_display_mode_from_query("junk", "junk"), std::nullopt);
    EXPECT_EQ(preview_display_mode_from_query("", ""), std::nullopt);
    // Outline pass: cel and cel+wire yes, wireframe alone no.
    EXPECT_TRUE(preview_outline_enabled(PreviewDisplayMode::Cel));
    EXPECT_FALSE(preview_outline_enabled(PreviewDisplayMode::Wireframe));
    EXPECT_TRUE(preview_outline_enabled(PreviewDisplayMode::CelWireframe));
    EXPECT_FALSE(preview_wireframe_enabled(PreviewDisplayMode::Cel));
    EXPECT_TRUE(preview_wireframe_enabled(PreviewDisplayMode::Wireframe));
    EXPECT_TRUE(preview_wireframe_enabled(PreviewDisplayMode::CelWireframe));
    // Formula mode: formula lines only -- no mesh, no outline, no
    // barycentric wireframe. Every other mode draws the mesh.
    EXPECT_FALSE(preview_outline_enabled(PreviewDisplayMode::FormulaWireframe));
    EXPECT_FALSE(preview_wireframe_enabled(PreviewDisplayMode::FormulaWireframe));
    EXPECT_FALSE(preview_mesh_enabled(PreviewDisplayMode::FormulaWireframe));
    EXPECT_TRUE(preview_formula_enabled(PreviewDisplayMode::FormulaWireframe));
    for (const auto mode : {PreviewDisplayMode::Cel, PreviewDisplayMode::Wireframe,
                            PreviewDisplayMode::CelWireframe}) {
        EXPECT_TRUE(preview_mesh_enabled(mode));
        EXPECT_FALSE(preview_formula_enabled(mode));
    }
}

TEST(PreviewDisplayMode, FrameCarriesModeAndWidth) {
    PoseCameraState state;
    EXPECT_EQ(state.display_mode, PreviewDisplayMode::Cel);
    EXPECT_EQ(make_pose_frame(state, 0.6f, 1, 0).pose2[2], 0.0f);
    EXPECT_EQ(make_pose_frame(state, 0.6f, 1, 0).pose2[3], kPreviewWireWidthPx);
    state.display_mode = PreviewDisplayMode::CelWireframe;
    state.wire_width_px = 2.0f;
    const auto frame = make_preview_frame(state, 0.6f, 1, 0, false, 900, 1.6f);
    EXPECT_EQ(frame.pose2[2], 2.0f);
    EXPECT_EQ(frame.pose2[3], 2.0f);
    // Neutral zeroes the deformation, not the display mode, and the pose
    // deformation still applies in wireframe modes.
    const auto neutral = make_pose_frame(state, 0.6f, 1, 0, true);
    EXPECT_EQ(neutral.pose0[0], 0.0f);
    EXPECT_EQ(neutral.pose2[2], 2.0f);
    EXPECT_EQ(make_pose_frame(state, 0.6f, 1, 0).pose0[0], state.amount);
    state.wire_width_px = 100.0f;  // clamped to a sane px range
    EXPECT_LE(make_pose_frame(state, 0.6f, 1, 0).pose2[3], 8.0f);
}

TEST(PoseCamera, SmoothingConvergesWithoutOvershoot) {
    PoseWeights weights;
    const auto target = pose_weights_for(90, 4);
    for (int i = 0; i < 240; ++i) smooth_pose_weights(weights, target, 1.0f / 60.0f);
    EXPECT_NEAR(weights.side, target.side, 0.001f);
    EXPECT_LE(weights.side, target.side);
}

} // namespace
} // namespace ergo::studio::plugins::asset_import
