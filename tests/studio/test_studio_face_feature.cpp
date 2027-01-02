// Procedural face features (tools/studio/plugins/asset_import/face_feature.h):
// sector table interpolation/mirroring, SDF primitives, CPU shade mirror and
// tessellation displacement/levels. Pure CPU: no Pictor/Vulkan needed; the
// GLSL side is checked by compiling the shaders to SPIR-V.
#include "plugins/asset_import/face_feature.h"
#include "plugins/asset_import/pose_camera.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

namespace ergo::studio::plugins::asset_import {
namespace {

TEST(FaceFeature, SectorTableIsHalfTableNineKeys) {
    const auto& sectors = face_sectors();
    ASSERT_EQ(sectors.size(), 9u);
    for (std::size_t i = 0; i < sectors.size(); ++i)
        EXPECT_FLOAT_EQ(sectors[i].yaw_deg, 10.0f * static_cast<float>(i));
    // Front key is identity: no correction looking straight at the face.
    const auto front = face_correction(0.0f);
    EXPECT_FLOAT_EQ(front.eye_width[0], 1.0f);
    EXPECT_FLOAT_EQ(front.eye_width[1], 1.0f);
    EXPECT_FLOAT_EQ(front.eye_shift[0], 0.0f);
    EXPECT_FLOAT_EQ(front.eye_shift[1], 0.0f);
    EXPECT_FLOAT_EQ(front.mouth_width, 1.0f);
    EXPECT_FLOAT_EQ(front.iris_parallax, 0.0f);
    EXPECT_FLOAT_EQ(front.fade, 1.0f);
}

TEST(FaceFeature, CorrectionInterpolatesBetweenKeys) {
    // Halfway between the 40 and 50 degree keys (measured table).
    const auto c = face_correction(45.0f);
    EXPECT_NEAR(c.eye_width[0], 1.425f, 1e-6f);  // far eye (camera at +yaw)
    EXPECT_NEAR(c.eye_width[1], 0.67f, 1e-6f);   // near eye narrows
    EXPECT_NEAR(c.mouth_width, 1.20f, 1e-6f);
    // Exact keys return the table values.
    const auto k30 = face_correction(30.0f);
    EXPECT_NEAR(k30.eye_width[0], 1.35f, 1e-6f);
    EXPECT_NEAR(k30.eye_width[1], 0.74f, 1e-6f);
    EXPECT_NEAR(k30.nose_alpha, 0.85f, 1e-6f);
}

TEST(FaceFeature, CorrectionMirrorsForNegativeYaw) {
    // Left/right symmetry assumption: -yaw swaps near/far eyes and negates
    // every signed shift, magnitudes identical.
    const auto plus = face_correction(50.0f);
    const auto minus = face_correction(-50.0f);
    EXPECT_FLOAT_EQ(minus.eye_width[0], plus.eye_width[1]);
    EXPECT_FLOAT_EQ(minus.eye_width[1], plus.eye_width[0]);
    EXPECT_FLOAT_EQ(minus.eye_shift[0], -plus.eye_shift[1]);
    EXPECT_FLOAT_EQ(minus.eye_shift[1], -plus.eye_shift[0]);
    EXPECT_FLOAT_EQ(minus.eye_alpha[0], plus.eye_alpha[1]);
    EXPECT_FLOAT_EQ(minus.nose_shift, -plus.nose_shift);
    EXPECT_FLOAT_EQ(minus.mouth_shift, -plus.mouth_shift);
    EXPECT_FLOAT_EQ(minus.iris_parallax, -plus.iris_parallax);
    EXPECT_FLOAT_EQ(minus.mouth_width, plus.mouth_width);
}

TEST(FaceFeature, CorrectionDirectionsAndCaps) {
    for (float yaw = 0.0f; yaw <= 80.0f; yaw += 5.0f) {
        const auto c = face_correction(yaw);
        // Far eye (u<0.5 when camera is at +yaw) widens against
        // foreshortening; near eye narrows (it stretches 1.60x by yaw 40
        // uncorrected, measured on Banko v5).
        EXPECT_GE(c.eye_width[0], 1.0f);
        EXPECT_LE(c.eye_width[0], 1.45f);
        EXPECT_LE(c.eye_width[1], 1.0f);
        EXPECT_GE(c.eye_width[1], 0.60f);
        // Mouth (1/cos)^0.5 partial compensation to yaw 50, then
        // released so the profile lips close (0.85 at yaw 80).
        EXPECT_GE(c.mouth_width, 0.85f);
        EXPECT_LE(c.mouth_width, 1.65f);
        // Far eye / nose / mouth slide toward the camera side (+u for
        // +yaw); the near eye is pulled slightly back toward the nose.
        EXPECT_GE(c.eye_shift[0], 0.0f);
        EXPECT_LE(c.eye_shift[1], 0.0f);
        EXPECT_GE(c.nose_shift, 0.0f);
        EXPECT_GE(c.mouth_shift, 0.0f);
        EXPECT_GE(c.iris_parallax, 0.0f);
    }
    // Nose: strongest from the front, absorbed into the profile; the
    // drawn line lengthens diagonally.
    EXPECT_GT(face_correction(0.0f).nose_alpha, face_correction(50.0f).nose_alpha);
    EXPECT_LT(face_correction(80.0f).nose_alpha, face_correction(50.0f).nose_alpha);
    EXPECT_LT(face_correction(0.0f).nose_length, face_correction(60.0f).nose_length);
    // Far eye stays until yaw 40, then fades out (occluded from 60);
    // whole face fades to the back.
    EXPECT_FLOAT_EQ(face_correction(40.0f).eye_alpha[0], 1.0f);
    EXPECT_LT(face_correction(80.0f).eye_alpha[0], 0.5f);
    EXPECT_FLOAT_EQ(face_correction(180.0f).fade, 0.0f);
    EXPECT_GT(face_correction(90.0f).fade, 0.0f);
    EXPECT_LT(face_correction(90.0f).fade, 1.0f);
}

TEST(FaceFeature, SdfPrimitives) {
    // Ellipse: centre inside by the smaller radius, boundary ~0.
    EXPECT_NEAR(sd_ellipse(0.0f, 0.0f, 0.085f, 0.058f), -0.058f, 1e-6f);
    EXPECT_NEAR(sd_ellipse(0.085f, 0.0f, 0.085f, 0.058f), 0.0f, 1e-6f);
    EXPECT_NEAR(sd_ellipse(0.0f, 0.058f, 0.085f, 0.058f), 0.0f, 1e-6f);
    EXPECT_GT(sd_ellipse(0.2f, 0.0f, 0.085f, 0.058f), 0.1f);
    // Segment distance clamps to the endpoints.
    EXPECT_NEAR(sd_segment(0.5f, 0.1f, 0.0f, 0.0f, 1.0f, 0.0f), 0.1f, 1e-6f);
    EXPECT_NEAR(sd_segment(2.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f), 1.0f, 1e-6f);
    // Mouth arc passes through (0, depth) and (+-half_w, 0).
    EXPECT_NEAR(sd_mouth_arc(0.0f, 0.010f, 0.048f, 0.010f), 0.0f, 1e-6f);
    EXPECT_NEAR(sd_mouth_arc(0.048f, 0.0f, 0.048f, 0.010f), 0.0f, 1e-6f);
    EXPECT_GT(sd_mouth_arc(0.0f, -0.02f, 0.048f, 0.010f), 0.02f);
}

TEST(FaceFeature, ShadeMaskAndLayers) {
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    const std::array<float, 3> skin{p.skin[0], p.skin[1], p.skin[2]};
    const std::array<float, 3> painted{0.0f, 0.0f, 0.0f};  // black texel
    const auto c = face_correction(0.0f);
    // Outside the feature regions the texel is untouched.
    EXPECT_EQ(face_feature_shade(0.10f, 0.30f, painted, skin, p, c), painted);
    // Inside the eye mask but below the opening, the painted texel is
    // masked back to skin.
    const auto masked = face_feature_shade(0.5f - p.eye_offset_u,
                                           p.eye_center_v + p.eye_half_h * 1.15f,
                                           painted, skin, p, c);
    for (int i = 0; i < 3; ++i) EXPECT_NEAR(masked[i], skin[i], 0.02f);
    // Eye centre is pupil-dark, eye corner is sclera-bright, upper edge is
    // lash-dark.
    const float eye_u = 0.5f - p.eye_offset_u;
    const auto pupil = face_feature_shade(eye_u, p.eye_center_v + 0.002f,
                                          skin, skin, p, c);
    EXPECT_LT(pupil[0], 0.10f);
    const auto sclera = face_feature_shade(eye_u - p.eye_half_w * 0.8f,
                                           p.eye_center_v, skin, skin, p, c);
    EXPECT_GT(sclera[0], 0.9f);
    const auto lash = face_feature_shade(eye_u, p.eye_center_v - p.eye_half_h * 0.75f,
                                         skin, skin, p, c);
    EXPECT_LT(lash[0], 0.2f);
    // Mouth arc centre is thin pink (lighter and pinker than skin:
    // red high, green lowest) and the nose point differs from skin.
    const auto mouth = face_feature_shade(0.5f, p.mouth_center_v + p.mouth_depth,
                                          skin, skin, p, c);
    EXPECT_GT(mouth[0], 0.7f);
    EXPECT_GT(mouth[0], mouth[2]);
    EXPECT_GT(mouth[2], mouth[1]);
    const auto nose = face_feature_shade(0.5f, p.nose_v, skin, skin, p, c);
    EXPECT_LT(nose[0], skin[0] - 0.05f);
    // Back of the head: fade 0, texel unchanged everywhere.
    const auto back = face_correction(180.0f);
    EXPECT_EQ(face_feature_shade(eye_u, p.eye_center_v, painted, skin, p, back),
              painted);
}

TEST(FaceFeature, EyeTouchGradientAndSpacing) {
    // Banko eyes sit closer together than painted (0.177 -> 0.171) and
    // the eye is the dignified ("rin to shita") eye redrawn from
    // the CLIP STUDIO reference (oekaki/archives/152284): sharp
    // sideways outer corner, iris ~56% of the opening width, deep
    // ruby with a pale lower crescent, tall pupil, round highlight
    // on the outer-upper iris rim.
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    EXPECT_FLOAT_EQ(p.eye_offset_u, 0.171f);
    const std::array<float, 3> skin{p.skin[0], p.skin[1], p.skin[2]};
    const auto c = face_correction(0.0f);
    const float eye_u = 0.5f + p.eye_offset_u;  // u>0.5 eye
    const float icy = p.eye_center_v + 0.006f;
    const float iry = p.iris_radius_u * 1.19f;
    const auto upper = face_feature_shade(eye_u - 0.020f, icy - iry * 0.55f + 0.0037f,
                                          skin, skin, p, c);
    const auto lower = face_feature_shade(eye_u - 0.020f, icy + iry * 0.65f + 0.0037f,
                                          skin, skin, p, c);
    EXPECT_LT(upper[0], 0.20f);          // deep ruby top
    EXPECT_GT(lower[0], upper[0] + 0.15f);  // subtle gradient down
    EXPECT_LT(lower[0], 0.85f);          // pale crescent, not pink-white
    EXPECT_FLOAT_EQ(p.eye_half_w, 0.082f);
    EXPECT_FLOAT_EQ(p.eye_half_h, 0.052f);
    EXPECT_FLOAT_EQ(p.iris_radius_u, 0.046f);  // ~56% of opening width
    EXPECT_FLOAT_EQ(p.iris_glow, 0.55f);
    EXPECT_FLOAT_EQ(p.pupil_scale, 1.25f);
    EXPECT_FLOAT_EQ(p.highlight_side, 0.62f);  // outer-upper rim
    EXPECT_FLOAT_EQ(p.lower_lash, 1.0f);
    EXPECT_GT(lower[0], lower[1] + 0.3f);  // still red, not blue
    // Main highlight: outer-upper iris rim, near-white.
    const auto hl = face_feature_shade(eye_u + 0.0285f, icy - 0.014f - 0.0052f,
                                       skin, skin, p, c);
    EXPECT_GT(hl[0], 0.95f);
    EXPECT_GT(hl[1], 0.95f);
    // Sclera top is under the eyelid shadow, darker than the bottom.
    const auto sclera_top = face_feature_shade(eye_u - 0.060f,
                                               p.eye_center_v - 0.010f + 0.011f,
                                               skin, skin, p, c);
    const auto sclera_bot = face_feature_shade(eye_u - 0.060f,
                                               p.eye_center_v + p.eye_half_h * 0.4f + 0.011f,
                                               skin, skin, p, c);
    EXPECT_LT(sclera_top[0], sclera_bot[0]);
    // Wet look (painted texture eye, tex.html): the sclera gradient
    // warms toward the lower lid (green/red ratio drops), the tear
    // line brightens the lower edge, and the highlight halo melts
    // into the iris instead of ending at a hard disc edge.
    EXPECT_LT(sclera_bot[1] / sclera_bot[0], sclera_top[1] / sclera_top[0]);
    const auto tear = face_feature_shade(eye_u - 0.060f,
                                         p.eye_center_v + 0.030f + 0.011f,
                                         skin, skin, p, c);
    const auto above_tear = face_feature_shade(eye_u - 0.060f,
                                               p.eye_center_v + 0.018f + 0.011f,
                                               skin, skin, p, c);
    EXPECT_GT(tear[0], above_tear[0]);
    const auto halo = face_feature_shade(eye_u + 0.020f,
                                         icy - 0.014f - 0.0037f, skin, skin, p, c);
    const auto plain_iris = face_feature_shade(eye_u - 0.038f,
                                               icy - 0.014f + 0.0069f, skin, skin, p, c);
    EXPECT_GT(halo[0], plain_iris[0] + 0.05f);
    // Lash translucency: the wing tip lets the skin show through, so
    // it is much lighter than the dense wing root.
    const auto wing_root = face_feature_shade(
        eye_u + p.eye_half_w * 0.80f, p.eye_center_v - p.eye_half_h * 1.10f,
        skin, skin, p, c);
    const auto wing_tip = face_feature_shade(
        eye_u + p.eye_half_w * 1.10f, p.eye_center_v - p.eye_half_h * 1.25f,
        skin, skin, p, c);
    EXPECT_GT(wing_tip[0], wing_root[0] + 0.15f);
    // Upturned (tsurime): at the same height above the eye centre
    // the outer corner is inside the opening (sclera/lash, dark)
    // while the inner corner has already dropped below it (skin).
    // The centre line shears 0.015 v per half width, so the outer
    // corner sits 0.030 v above the inner.
    const auto outer_corner = face_feature_shade(
        eye_u + p.eye_half_w * 0.98f, p.eye_center_v - 0.015f,
        skin, skin, p, c);
    const auto inner_corner = face_feature_shade(
        eye_u - p.eye_half_w * 0.98f, p.eye_center_v - 0.015f,
        skin, skin, p, c);
    EXPECT_LT(outer_corner[0], inner_corner[0] - 0.25f);
    EXPECT_NEAR(inner_corner[0], skin[0], 0.08f);
}

TEST(FaceFeature, BankoEyelinerThickerAndStraighter) {
    // Dignified eye fitted to Banko only (CLIP STUDIO reference):
    // thick lash band, near-straight upper lid line, sharp outer
    // corner extending sideways. Suihime and generic keep the
    // shared defaults unchanged.
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    EXPECT_FLOAT_EQ(p.eye_top_power, 3.0f);
    EXPECT_FLOAT_EQ(p.lash_scale, 1.75f);
    EXPECT_FLOAT_EQ(p.lash_root_alpha, 1.0f);
    EXPECT_FLOAT_EQ(p.lash_tip_drop, 0.32f);
    EXPECT_FLOAT_EQ(p.eye_tilt, 0.015f);
    EXPECT_FLOAT_EQ(p.wing_reach, 1.22f);
    EXPECT_FLOAT_EQ(p.wing_lift, 0.10f);
    for (const auto preset :
         {FaceFeaturePreset::Suihime, FaceFeaturePreset::Generic}) {
        const auto& q = face_feature_params(preset);
        EXPECT_FLOAT_EQ(q.eye_top_power, 2.0f);
        EXPECT_FLOAT_EQ(q.lash_scale, 1.0f);
        EXPECT_FLOAT_EQ(q.lash_root_alpha, 0.97f);
        EXPECT_FLOAT_EQ(q.lash_tip_drop, 0.37f);
        EXPECT_FLOAT_EQ(q.eye_tilt, 0.013f);
        EXPECT_FLOAT_EQ(q.wing_reach, 1.02f);
        EXPECT_FLOAT_EQ(q.wing_lift, 0.18f);
        EXPECT_FLOAT_EQ(q.iris_glow, 0.30f);
        EXPECT_FLOAT_EQ(q.pupil_scale, 1.0f);
        EXPECT_FLOAT_EQ(q.highlight_side, -0.38f);
        EXPECT_FLOAT_EQ(q.lower_lash, 0.0f);
    }
    const std::array<float, 3> skin{p.skin[0], p.skin[1], p.skin[2]};
    const auto c = face_correction(0.0f);
    const float eye_u = 0.5f + p.eye_offset_u;
    // Straighter top edge: at half width the superellipse top sits
    // higher than the ellipse arc, so a probe just under the Banko
    // line is lash-dark where the ellipse version is already skin.
    FaceFeatureParams ellipse = p;
    ellipse.eye_top_power = 2.0f;
    const float probe_u = eye_u + p.eye_half_w * 0.5f;
    const float probe_v = p.eye_center_v - 0.0535f;
    const auto straight = face_feature_shade(probe_u, probe_v, skin, skin, p, c);
    const auto arc = face_feature_shade(probe_u, probe_v, skin, skin, ellipse, c);
    EXPECT_LT(straight[0], 0.25f);
    EXPECT_GT(arc[0], straight[0] + 0.3f);
    // Thicker band: deeper inside the opening on the inner sclera the
    // scaled band still lays lash colour where the unscaled band has
    // already faded out.
    FaceFeatureParams thin = p;
    thin.lash_scale = 1.0f;
    thin.lash_root_alpha = 0.97f;
    thin.lash_tip_drop = 0.37f;
    const auto thick = face_feature_shade(eye_u - 0.060f,
                                          p.eye_center_v - 0.028f,
                                          skin, skin, p, c);
    const auto thin_col = face_feature_shade(eye_u - 0.060f,
                                             p.eye_center_v - 0.028f,
                                             skin, skin, thin, c);
    EXPECT_LT(thick[0], thin_col[0] - 0.08f);
    // The frame carries the eyeliner parameters to the shader.
    PoseCameraState state;
    state.face_mode = FaceFeatureMode::Fragment;
    const auto frame = make_preview_frame(state, 0.6f, 1.0f, 0.0f, false,
                                          900.0f, 1.6f, FaceFeaturePreset::Banko);
    EXPECT_FLOAT_EQ(frame.face_eye[0], 3.0f);
    EXPECT_FLOAT_EQ(frame.face_eye[1], 1.75f);
    EXPECT_FLOAT_EQ(frame.face_eye[2], 1.0f);
    EXPECT_FLOAT_EQ(frame.face_eye[3], 0.32f);
    EXPECT_FLOAT_EQ(frame.face_eye2[0], 0.015f);
    EXPECT_FLOAT_EQ(frame.face_eye2[1], 1.22f);
    EXPECT_FLOAT_EQ(frame.face_eye2[2], 0.10f);
    const auto sui_frame = make_preview_frame(
        state, 0.6f, 1.0f, 0.0f, false, 900.0f, 1.6f,
        FaceFeaturePreset::Suihime);
    EXPECT_FLOAT_EQ(sui_frame.face_eye[0], 2.0f);
    EXPECT_FLOAT_EQ(sui_frame.face_eye[1], 1.0f);
    EXPECT_FLOAT_EQ(sui_frame.face_eye2[0], 0.013f);
    EXPECT_FLOAT_EQ(sui_frame.face_eye2[1], 1.02f);
    EXPECT_FLOAT_EQ(frame.face_eye3[0], 0.55f);
    EXPECT_FLOAT_EQ(frame.face_eye3[1], 1.25f);
    EXPECT_FLOAT_EQ(frame.face_eye3[2], 0.62f);
    EXPECT_FLOAT_EQ(frame.face_eye3[3], 1.0f);
    EXPECT_FLOAT_EQ(sui_frame.face_eye3[0], 0.30f);
    EXPECT_FLOAT_EQ(sui_frame.face_eye3[3], 0.0f);
}

TEST(FaceFeature, ShadeParallaxSlidesIrisTowardCamera) {
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    const std::array<float, 3> skin{p.skin[0], p.skin[1], p.skin[2]};
    // Far eye at yaw 60: centre shifted +0.078 toward the nose and the
    // iris slid a further +0.014 toward the camera, so the shifted iris
    // centre is pupil-dark where the front view has plain skin.
    const float probe_u = 0.5f - p.eye_offset_u + 0.078f + 0.014f;
    const auto front = face_feature_shade(probe_u, p.eye_center_v + 0.002f,
                                          skin, skin, p, face_correction(0.0f));
    const auto turned = face_feature_shade(probe_u, p.eye_center_v + 0.002f,
                                           skin, skin, p, face_correction(60.0f));
    EXPECT_LT(turned[0], front[0] - 0.3f);
    EXPECT_GT(face_correction(60.0f).iris_parallax, 0.0f);
}

TEST(FaceFeature, FrontFactorSuppressesBackOfHead) {
    // Face UVs are shared with the back of the head/ears: front=0 must
    // leave the texel untouched even at the eye centre.
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    const std::array<float, 3> skin{p.skin[0], p.skin[1], p.skin[2]};
    const std::array<float, 3> painted{0.0f, 0.0f, 0.0f};
    const float eye_u = 0.5f - p.eye_offset_u;
    EXPECT_EQ(face_feature_shade(eye_u, p.eye_center_v, painted, skin, p,
                                 face_correction(0.0f), 0.0f),
              painted);
    EXPECT_FLOAT_EQ(face_displacement(eye_u, p.eye_center_v - p.eye_half_h, p,
                                      face_correction(0.0f), 0.0f),
                    0.0f);
}

TEST(FaceFeature, DisplacementAndTessLevel) {
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    const auto c = face_correction(0.0f);
    // Eyelid ring bulges (fox-eye opening top edge sits at ~0.95 of
    // the half height after the top compression), iris recesses, far
    // away is flat.
    const float eye_u = 0.5f - p.eye_offset_u;
    EXPECT_GT(face_displacement(eye_u, p.eye_center_v - p.eye_half_h * 0.95f, p, c), 0.0005f);
    EXPECT_LT(face_displacement(eye_u, p.eye_center_v + 0.002f, p, c), 0.0f);
    EXPECT_FLOAT_EQ(face_displacement(0.1f, 0.3f, p, c), 0.0f);
    // Nose ridge on the centre line.
    EXPECT_GT(face_displacement(0.5f, p.nose_v - 0.05f, p, c), 0.0005f);
    // Tessellation: level 1 outside the band, subdivided inside, capped.
    EXPECT_FLOAT_EQ(face_tess_level(0.0f, 0.1f, 0.0f, 0.1f, p), 1.0f);
    EXPECT_GE(face_tess_level(0.30f, 0.34f, 0.60f, 0.65f, p), 2.0f);
    EXPECT_LE(face_tess_level(0.2f, 0.8f, 0.5f, 0.95f, p), 12.0f);
}

TEST(FaceFeature, QueryParsingAndPresets) {
    EXPECT_EQ(parse_face_feature_mode("1"), FaceFeatureMode::Fragment);
    EXPECT_EQ(parse_face_feature_mode("2"), FaceFeatureMode::Tessellated);
    EXPECT_EQ(parse_face_feature_mode("0"), FaceFeatureMode::Off);
    EXPECT_EQ(parse_face_feature_mode("tess"), FaceFeatureMode::Tessellated);
    EXPECT_EQ(parse_face_feature_mode(""), std::nullopt);
    EXPECT_EQ(parse_face_feature_mode(nullptr), std::nullopt);
    EXPECT_EQ(parse_face_feature_mode("yes"), std::nullopt);
    EXPECT_EQ(parse_face_feature_preset("banko"), FaceFeaturePreset::Banko);
    EXPECT_EQ(parse_face_feature_preset("suihime"), FaceFeaturePreset::Suihime);
    EXPECT_EQ(parse_face_feature_preset(""), std::nullopt);
    EXPECT_EQ(face_preset_for_hint("banko_v5.glb"), FaceFeaturePreset::Banko);
    EXPECT_EQ(face_preset_for_hint("Suihime_v5.glb"), FaceFeaturePreset::Suihime);
    EXPECT_EQ(face_preset_for_hint("other.glb"), FaceFeaturePreset::Generic);
    EXPECT_EQ(face_preset_for_hint(nullptr), FaceFeaturePreset::Generic);
    // Default state is off, so existing rendering is unchanged.
    EXPECT_EQ(PoseCameraState{}.face_mode, FaceFeatureMode::Off);
}

TEST(FaceFeature, FrameCarriesCorrection) {
    PoseCameraState state;
    state.azimuth_deg = 30.0f;
    state.elevation_deg = 5.0f;
    state.enabled = false;  // no head twist: effective yaw = azimuth
    state.face_mode = FaceFeatureMode::Fragment;
    const auto frame = make_preview_frame(state, 0.6f, 1.0f, 0.0f, false,
                                          900.0f, 1.6f, FaceFeaturePreset::Banko);
    EXPECT_FLOAT_EQ(frame.face0[0], 1.0f);
    EXPECT_NEAR(frame.face0[1], 30.0f, 1e-4f);
    EXPECT_NEAR(frame.face1[0], 1.35f, 1e-6f);  // far eye width at yaw 30
    EXPECT_NEAR(frame.face_uv0[0],
                 face_feature_params(FaceFeaturePreset::Banko).eye_offset_u, 1e-6f);
    // Neutral catalog frame still carries the mode the caller asked for,
    // but a default state is off.
    const auto off = make_preview_frame(PoseCameraState{}, 0.6f, 1.0f, 0.0f,
                                        true, 900.0f, 1.6f);
    EXPECT_FLOAT_EQ(off.face0[0], 0.0f);
}

TEST(FaceFeature, GlassesCheatSectorValues) {
    // Front: no rotation/push, but the frame is narrowed by the base
    // scale so the lens centres stay on the closer-together SDF eyes.
    const auto front = face_correction(0.0f);
    EXPECT_FLOAT_EQ(front.glasses_rot_deg, 0.0f);
    EXPECT_FLOAT_EQ(front.glasses_scale_x, kGlassesBaseScaleX);
    EXPECT_FLOAT_EQ(front.glasses_shift_x, 0.0f);
    EXPECT_FLOAT_EQ(front.glasses_push_z, 0.0f);
    // Measured keys: rotation grows with yaw to 50, then returns to
    // identity from yaw 60 (modelled position reads better in
    // profile); the 50 -> 60 segment interpolates back out.
    EXPECT_NEAR(face_correction(30.0f).glasses_rot_deg, 7.5f, 1e-6f);
    EXPECT_NEAR(face_correction(50.0f).glasses_rot_deg, 12.0f, 1e-6f);
    EXPECT_NEAR(face_correction(55.0f).glasses_rot_deg, 6.0f, 1e-6f);
    EXPECT_FLOAT_EQ(face_correction(60.0f).glasses_rot_deg, 0.0f);
    EXPECT_FLOAT_EQ(face_correction(70.0f).glasses_rot_deg, 0.0f);
    EXPECT_FLOAT_EQ(face_correction(80.0f).glasses_rot_deg, 0.0f);
    EXPECT_FLOAT_EQ(face_correction(60.0f).glasses_scale_x, kGlassesBaseScaleX);
    EXPECT_FLOAT_EQ(face_correction(80.0f).glasses_scale_x, kGlassesBaseScaleX);
    EXPECT_NEAR(face_correction(45.0f).glasses_rot_deg, 11.0f, 1e-6f);
    EXPECT_NEAR(face_correction(50.0f).glasses_scale_x,
                0.91f * kGlassesBaseScaleX, 1e-6f);
    EXPECT_GT(face_correction(50.0f).glasses_push_z, 0.0f);
    EXPECT_FLOAT_EQ(face_correction(60.0f).glasses_push_z, 0.0f);
    EXPECT_FLOAT_EQ(face_correction(80.0f).glasses_push_z, 0.0f);
    // Mirrored for negative yaw; faded out toward the back.
    EXPECT_FLOAT_EQ(face_correction(-50.0f).glasses_rot_deg,
                    -face_correction(50.0f).glasses_rot_deg);
    EXPECT_FLOAT_EQ(face_correction(-50.0f).glasses_scale_x,
                    face_correction(50.0f).glasses_scale_x);
    EXPECT_NEAR(face_correction(180.0f).glasses_rot_deg, 0.0f, 1e-6f);
    EXPECT_NEAR(face_correction(180.0f).glasses_scale_x, 1.0f, 1e-6f);
}

TEST(FaceFeature, GlassesTransformMovesFrameToCameraSide) {
    // Pivot near the ear line, frame front ahead of it (Banko-like,
    // normalized): at +yaw the front centre must move toward +X (the
    // camera side, where the SDF eyes shifted) and the far lens
    // forward, while the temple ends stay near the pivot depth.
    const std::array<float, 3> pivot{0.0f, 0.89f, 0.0f};
    const auto c = face_correction(50.0f);
    const auto front = glasses_transform({0.0f, 0.89f, 0.066f}, pivot, c);
    EXPECT_GT(front[0], 0.010f);           // carried to the camera side
    EXPECT_GT(front[2], 0.060f);           // still in front of the face
    const auto far_lens = glasses_transform({-0.030f, 0.89f, 0.066f}, pivot, c);
    const auto near_lens = glasses_transform({0.030f, 0.89f, 0.066f}, pivot, c);
    EXPECT_GT(far_lens[2], near_lens[2]);  // far lens comes forward
    const auto temple = glasses_transform({0.057f, 0.89f, -0.016f}, pivot, c);
    EXPECT_LT(std::abs(temple[2] - (-0.016f)), 0.020f);
    // Yaw 0: only the base narrowing acts (x pulled toward the pivot
    // by kGlassesBaseScaleX, z untouched).
    const std::array<float, 3> p{0.03f, 0.89f, 0.066f};
    const auto front_p = glasses_transform(p, pivot, face_correction(0.0f));
    EXPECT_NEAR(front_p[0], 0.03f * kGlassesBaseScaleX, 1e-6f);
    EXPECT_FLOAT_EQ(front_p[2], p[2]);
    // Direction rotation preserves length and turns toward +X.
    const auto dir = glasses_rotate_direction({0.0f, 0.0f, 1.0f}, c);
    EXPECT_GT(dir[0], 0.0f);
    EXPECT_NEAR(std::sqrt(dir[0] * dir[0] + dir[2] * dir[2]), 1.0f, 1e-6f);
    // Query parsing.
    EXPECT_EQ(parse_glasses_correction("1"), true);
    EXPECT_EQ(parse_glasses_correction("on"), true);
    EXPECT_EQ(parse_glasses_correction("0"), false);
    EXPECT_EQ(parse_glasses_correction("off"), false);
    EXPECT_EQ(parse_glasses_correction(""), std::nullopt);
    EXPECT_EQ(parse_glasses_correction(nullptr), std::nullopt);
}

TEST(FaceFeature, GlassesFrameEnabledOnlyWithFace) {
    PoseCameraState state;
    state.azimuth_deg = 50.0f;
    state.enabled = false;
    const std::array<float, 3> pivot{0.0f, 0.89f, 0.0f};
    // Face off: glasses stay modelled even though the toggle is on.
    auto frame = make_preview_frame(state, 0.6f, 1.0f, 0.0f, false, 900.0f,
                                    1.6f, FaceFeaturePreset::Banko, pivot, true);
    EXPECT_FLOAT_EQ(frame.glasses1[3], 0.0f);
    // Face on + glasses present: enabled, sector values carried.
    state.face_mode = FaceFeatureMode::Fragment;
    frame = make_preview_frame(state, 0.6f, 1.0f, 0.0f, false, 900.0f, 1.6f,
                               FaceFeaturePreset::Banko, pivot, true);
    EXPECT_FLOAT_EQ(frame.glasses1[3], 1.0f);
    EXPECT_NEAR(frame.glasses0[0], 12.0f, 1e-4f);
    EXPECT_NEAR(frame.glasses0[1], 0.91f * kGlassesBaseScaleX, 1e-6f);
    EXPECT_FLOAT_EQ(frame.glasses1[1], 0.89f);
    // Toggle off, or no glasses materials: disabled.
    state.glasses_correction = false;
    frame = make_preview_frame(state, 0.6f, 1.0f, 0.0f, false, 900.0f, 1.6f,
                               FaceFeaturePreset::Banko, pivot, true);
    EXPECT_FLOAT_EQ(frame.glasses1[3], 0.0f);
    state.glasses_correction = true;
    frame = make_preview_frame(state, 0.6f, 1.0f, 0.0f, false, 900.0f, 1.6f,
                               FaceFeaturePreset::Banko, pivot, false);
    EXPECT_FLOAT_EQ(frame.glasses1[3], 0.0f);
}


TEST(FaceFeature, CompactLayoutAndClosedProfileLips) {
    // Banko vertical layout is compacted against the long-face read:
    // eyes lower, nose/mouth higher than painted, span 0.213 -> 0.197.
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    EXPECT_FLOAT_EQ(p.eye_center_v, 0.641f);
    EXPECT_FLOAT_EQ(p.nose_v, 0.744f);
    EXPECT_FLOAT_EQ(p.mouth_center_v, 0.838f);
    EXPECT_NEAR(p.mouth_center_v - p.eye_center_v, 0.197f, 1e-6f);
    // Thin pink lips.
    EXPECT_GT(p.mouth[0], 0.7f);
    EXPECT_GT(p.mouth[0], p.mouth[2]);
    EXPECT_GT(p.mouth[2], p.mouth[1]);
    // Lower-face lift: zero at the eye line, peak at the chin
    // (~0.0031 normalized, about 5mm on Banko), gone into the neck
    // and at the back of the head; generic preset is off.
    const auto c = face_correction(0.0f);
    EXPECT_FLOAT_EQ(face_compact_offset_y(p.compact_eye_y, p, c), 0.0f);
    EXPECT_NEAR(face_compact_offset_y(p.compact_eye_y - 0.057f, p, c),
                0.055f * 0.057f, 1e-6f);
    EXPECT_LT(face_compact_offset_y(p.compact_eye_y - 0.057f * 1.45f, p, c),
              1e-6f);
    EXPECT_FLOAT_EQ(face_compact_offset_y(p.compact_eye_y - 0.057f, p,
                                          face_correction(180.0f)),
                    0.0f);
    const auto& g = face_feature_params(FaceFeaturePreset::Generic);
    EXPECT_FLOAT_EQ(face_compact_offset_y(g.compact_eye_y - 0.057f, g, c),
                    0.0f);
    // Lips close in profile: arc flattens and width compensation is
    // released from yaw 60, while the front keeps the smile arc.
    EXPECT_FLOAT_EQ(face_correction(0.0f).mouth_depth_scale, 1.0f);
    EXPECT_LT(face_correction(80.0f).mouth_depth_scale, 0.25f);
    EXPECT_LT(face_correction(80.0f).mouth_width, 1.0f);
    EXPECT_GT(face_correction(50.0f).mouth_width, 1.2f);
}
TEST(FaceFeature, FrontChinSharpening) {
    // Banko only; generic/Suihime keep the modelled chin.
    const auto& p = face_feature_params(FaceFeaturePreset::Banko);
    EXPECT_FLOAT_EQ(p.chin_sharp, 0.14f);
    EXPECT_FLOAT_EQ(face_feature_params(FaceFeaturePreset::Suihime).chin_sharp,
                    0.0f);
    EXPECT_FLOAT_EQ(face_feature_params(FaceFeaturePreset::Generic).chin_sharp,
                    0.0f);
    // Front factor: full to |yaw| 20, gone by 50 (profile untouched).
    EXPECT_FLOAT_EQ(face_correction(0.0f).chin_front, 1.0f);
    EXPECT_FLOAT_EQ(face_correction(20.0f).chin_front, 1.0f);
    EXPECT_NEAR(face_correction(35.0f).chin_front, 0.5f, 1e-6f);
    EXPECT_FLOAT_EQ(face_correction(50.0f).chin_front, 0.0f);
    EXPECT_FLOAT_EQ(face_correction(-80.0f).chin_front, 0.0f);
    // Jaw side vertex below the mouth pulls toward the centre line
    // from the front, and is identity in profile / above the mouth.
    const std::array<float, 3> jaw{0.030f, p.compact_eye_y - 0.045f, 0.040f};
    const auto sharp = face_chin_sharp_transform(jaw, p, face_correction(0.0f));
    EXPECT_LT(sharp[0], jaw[0] * 0.90f);
    EXPECT_GT(sharp[0], jaw[0] * 0.80f);
    EXPECT_FLOAT_EQ(face_chin_sharp_transform(jaw, p, face_correction(60.0f))[0],
                    jaw[0]);
    const std::array<float, 3> cheek{0.040f, p.compact_eye_y, 0.030f};
    EXPECT_FLOAT_EQ(face_chin_sharp_transform(cheek, p, face_correction(0.0f))[0],
                    cheek[0]);
    // Chin tip drops a touch; centre x stays centred.
    const std::array<float, 3> tip{0.0f, p.compact_eye_y - 0.057f, 0.050f};
    const auto tip_sharp = face_chin_sharp_transform(tip, p, face_correction(0.0f));
    EXPECT_FLOAT_EQ(tip_sharp[0], 0.0f);
    EXPECT_LT(tip_sharp[1], tip[1]);
    EXPECT_GT(tip_sharp[1], tip[1] - 0.003f);
}

TEST(FaceFeature, HairStrandGrooves) {
    // Strand grooves are periodic in u (36 around the circle), the
    // groove alpha peaks at strand boundaries and the per-strand
    // brightness varies so neighbouring locks separate.
    float max_groove = 0.0f, min_groove = 1.0f;
    float min_bright = 2.0f, max_bright = 0.0f;
    for (int i = 0; i < 720; ++i) {
        const auto hs = hair_strand(i / 720.0f, 0.3f);
        max_groove = std::max(max_groove, hs[1]);
        min_groove = std::min(min_groove, hs[1]);
        min_bright = std::min(min_bright, hs[0]);
        max_bright = std::max(max_bright, hs[0]);
    }
    EXPECT_GT(max_groove, 0.15f);
    EXPECT_LT(min_groove, 0.02f);
    EXPECT_GT(max_bright - min_bright, 0.03f);
    // Grooves strengthen toward the tips (peak alpha over u, since
    // the drift moves the groove positions with v).
    float peak_tip = 0.0f, peak_crown = 0.0f;
    for (int i = 0; i < 720; ++i) {
        peak_tip = std::max(peak_tip, hair_strand(i / 720.0f, 0.5f)[1]);
        peak_crown = std::max(peak_crown, hair_strand(i / 720.0f, 0.0f)[1]);
    }
    EXPECT_GT(peak_tip, peak_crown);
}
} // namespace
} // namespace ergo::studio::plugins::asset_import
