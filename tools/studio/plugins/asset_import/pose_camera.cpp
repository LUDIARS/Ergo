#include "pose_camera.h"

#include <algorithm>
#include <cmath>

namespace ergo::studio::plugins::asset_import {
namespace {

constexpr float kPi = 3.14159265358979323846f;
float rad(float deg) { return deg * kPi / 180.0f; }
float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
float smoothstep(float edge0, float edge1, float x) {
    const float t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}
float band(float h, float centre, float width) {
    const float d = (h - centre) / width;
    return std::exp(-d * d);
}

struct Vec3 { float x, y, z; };
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 normalize(Vec3 v) {
    const float len = std::sqrt(dot(v, v));
    return len > 0 ? Vec3{v.x / len, v.y / len, v.z / len} : v;
}

} // namespace

namespace {
bool text_equal(const char* a, const char* b) {
    if (!a || !b) return false;
    for (std::size_t i = 0;; ++i) {
        if (a[i] != b[i]) return false;
        if (a[i] == '\0') return true;
    }
}
} // namespace

const char* preview_display_mode_id(PreviewDisplayMode mode) {
    switch (mode) {
        case PreviewDisplayMode::Cel: return "cel";
        case PreviewDisplayMode::Wireframe: return "wire";
        case PreviewDisplayMode::CelWireframe: return "celwire";
        case PreviewDisplayMode::FormulaWireframe: return "formula";
    }
    return "cel";
}

const char* preview_display_mode_name(PreviewDisplayMode mode) {
    switch (mode) {
        case PreviewDisplayMode::Cel: return "セル影";
        case PreviewDisplayMode::Wireframe: return "ワイヤーフレーム";
        case PreviewDisplayMode::CelWireframe: return "セル影+ワイヤーフレーム";
        case PreviewDisplayMode::FormulaWireframe: return "数式ワイヤーフレーム";
    }
    return "セル影";
}

std::optional<PreviewDisplayMode> parse_preview_display_mode(const char* id) {
    if (text_equal(id, "cel")) return PreviewDisplayMode::Cel;
    if (text_equal(id, "wire")) return PreviewDisplayMode::Wireframe;
    if (text_equal(id, "celwire")) return PreviewDisplayMode::CelWireframe;
    if (text_equal(id, "formula")) return PreviewDisplayMode::FormulaWireframe;
    return std::nullopt;
}

std::optional<PreviewDisplayMode> preview_display_mode_from_query(const char* mode,
                                                                  const char* wire) {
    if (const auto parsed = parse_preview_display_mode(mode)) return parsed;
    if (text_equal(wire, "1") || text_equal(wire, "true") || text_equal(wire, "on"))
        return PreviewDisplayMode::Wireframe;
    if (text_equal(wire, "0") || text_equal(wire, "false") || text_equal(wire, "off"))
        return PreviewDisplayMode::Cel;
    return std::nullopt;
}

std::optional<bool> parse_mj_lighting(const char* text) {
    if (text_equal(text, "mj") || text_equal(text, "1")
        || text_equal(text, "true") || text_equal(text, "on"))
        return true;
    if (text_equal(text, "off") || text_equal(text, "0")
        || text_equal(text, "false"))
        return false;
    return std::nullopt;
}

std::optional<unsigned> parse_mj_light_mask(const char* text) {
    if (!text || !*text) return std::nullopt;
    unsigned mask = 0;
    for (const char* p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return std::nullopt;
        mask = mask * 10u + static_cast<unsigned>(*p - '0');
        if (mask > kMjLightAll) return std::nullopt;
    }
    return mask;
}

PreviewDisplayMode next_preview_display_mode(PreviewDisplayMode mode) {
    switch (mode) {
        case PreviewDisplayMode::Cel: return PreviewDisplayMode::Wireframe;
        case PreviewDisplayMode::Wireframe: return PreviewDisplayMode::CelWireframe;
        case PreviewDisplayMode::CelWireframe: return PreviewDisplayMode::FormulaWireframe;
        case PreviewDisplayMode::FormulaWireframe: return PreviewDisplayMode::Cel;
    }
    return PreviewDisplayMode::Cel;
}

bool preview_wireframe_enabled(PreviewDisplayMode mode) {
    return mode == PreviewDisplayMode::Wireframe
        || mode == PreviewDisplayMode::CelWireframe;
}

bool preview_outline_enabled(PreviewDisplayMode mode) {
    return mode == PreviewDisplayMode::Cel
        || mode == PreviewDisplayMode::CelWireframe;
}

bool preview_mesh_enabled(PreviewDisplayMode mode) {
    return mode != PreviewDisplayMode::FormulaWireframe;
}

bool preview_formula_enabled(PreviewDisplayMode mode) {
    return mode == PreviewDisplayMode::FormulaWireframe;
}

const std::array<PosePreset, 6>& pose_presets() {
    static const std::array<PosePreset, 6> presets{{
        {"hero",  "正面ヒーロー",         0,   5,  38, 1.02f, 0.52f},
        {"low",   "ローアングル煽り",     -18, -27, 55, 1.00f, 0.55f},
        {"high",  "ハイアングル見下ろし", 20,  38, 42, 1.00f, 0.46f},
        {"diag",  "斜め45°",              45,  12, 40, 1.00f, 0.52f},
        {"side",  "真横プロフィール",     90,  4,  28, 1.05f, 0.52f},
        {"back",  "背面",                 180, 10, 40, 1.05f, 0.52f},
    }};
    return presets;
}

const PosePreset* find_pose_preset(const char* id) {
    if (!id) return nullptr;
    for (const auto& preset : pose_presets())
        if (text_equal(preset.id, id)) return &preset;
    return nullptr;
}

void apply_pose_preset(PoseCameraState& state, const PosePreset& preset) {
    state.azimuth_deg = preset.azimuth_deg;
    state.elevation_deg = preset.elevation_deg;
    state.fov_deg = preset.fov_deg;
    state.distance_scale = preset.distance_scale;
    state.target_y = preset.target_y;
}

PoseWeights pose_weights_for(float azimuth_deg, float elevation_deg) {
    const float az = rad(azimuth_deg);
    // Front/side poses fade out as the camera goes strongly above or below;
    // the low/high poses take over there.
    const float level = 1.0f - clamp01((std::abs(elevation_deg) - 18.0f) / 25.0f);
    PoseWeights w;
    w.low = clamp01((-elevation_deg - 2.0f) / 26.0f);
    w.high = clamp01((elevation_deg - 8.0f) / 28.0f);
    w.side = std::pow(std::abs(std::sin(az)), 1.5f) * (0.35f + 0.65f * level);
    w.front = std::pow(std::max(std::cos(az), 0.0f), 2.0f) * level;
    w.twist_sign = std::sin(az) >= 0 ? 1.0f : -1.0f;
    return w;
}

void smooth_pose_weights(PoseWeights& weights, const PoseWeights& target, float dt_seconds) {
    const float damp = 1.0f - std::exp(-std::max(dt_seconds, 0.0f) * 5.0f);
    weights.low += (target.low - weights.low) * damp;
    weights.high += (target.high - weights.high) * damp;
    weights.side += (target.side - weights.side) * damp;
    weights.front += (target.front - weights.front) * damp;
    weights.twist_sign = target.twist_sign;
}

const char* pose_name(const PoseWeights& weights, bool enabled, float amount) {
    if (!enabled || amount < 0.02f) return "ニュートラル（変形なし）";
    const struct { float weight; const char* name; } candidates[] = {
        {weights.low, "煽りポーズ（脚伸長・胸張り）"},
        {weights.high, "見下ろしポーズ（頭部強調）"},
        {weights.side, "ツイストポーズ（上体・頭をカメラへ）"},
        {weights.front, "ヒーローポーズ（肩幅・コントラポスト）"},
    };
    const auto* best = &candidates[0];
    for (const auto& c : candidates) if (c.weight > best->weight) best = &c;
    return best->weight > 0.25f ? best->name : "ニュートラル";
}

std::array<float, 3> pose_deform_cpu(const std::array<float, 3>& point,
                                     const PoseWeights& w, float amount,
                                     bool breath, float time_seconds) {
    // Normalized space: min_y = 0, max_y = 1, height = 1. Keep in sync with
    // pose_deform() in asset_preview.vert.
    float x = point[0], y = point[1], z = point[2];
    const float h = clamp01(y);
    const float hip = band(h, 0.52f, 0.10f);
    const float chest = band(h, 0.72f, 0.11f);
    const float shoulder = band(h, 0.80f, 0.07f);
    const float head = smoothstep(0.82f, 0.93f, h);
    const float a = amount;
    if (a > 0.001f) {
        const float y_scale = 1.0f + a * (0.16f * w.low
                                        - 0.10f * w.high * (1.0f - 0.6f * head)
                                        - 0.025f * w.front);
        y *= y_scale;
        y += a * w.low * 0.05f * smoothstep(0.25f, 0.55f, h);
        z += a * (w.low * (0.055f * chest - 0.030f * head + 0.020f * hip)
                + w.high * (-0.020f * chest + 0.015f * head));
        x += a * w.front * (0.035f * hip - 0.028f * chest);
        x *= 1.0f + a * w.front * (0.13f * shoulder + 0.04f * hip);
        const float head_scale = 1.0f + a * w.high * 0.20f * head;
        x *= head_scale;
        z *= head_scale;
        y += a * w.high * 0.02f * head;
        const float silhouette = 1.0f + a * w.side * 0.035f * (chest + hip);
        x *= silhouette;
        z *= silhouette;
        const float twist = a * w.side * w.twist_sign
                          * (0.38f * smoothstep(0.45f, 0.85f, h) + 0.30f * head);
        const float c = std::cos(twist), s = std::sin(twist);
        const float rx = c * x + s * z;
        const float rz = -s * x + c * z;
        x = rx;
        z = rz;
    }
    if (breath) {
        const float b = std::sin(time_seconds * 1.7f);
        const float bs = 1.0f + 0.018f * b * chest;
        x *= bs;
        z *= bs;
        y += 0.003f * b * (chest + head);
    }
    return {x, y, z};
}

PoseFrame make_pose_frame(const PoseCameraState& state, float radius, float aspect,
                          float time_seconds, bool neutral) {
    radius = std::max(radius, 0.05f);
    aspect = std::max(aspect, 0.05f);
    const float fov = rad(std::clamp(state.fov_deg, 5.0f, 120.0f));
    const float distance = radius / std::sin(fov / 2.0f) * 1.02f
                         * std::clamp(state.distance_scale, 0.2f, 5.0f);
    const float az = rad(state.azimuth_deg);
    const float el = rad(std::clamp(state.elevation_deg, -80.0f, 80.0f));
    const Vec3 target{0, state.target_y, 0};
    const Vec3 eye{target.x + std::sin(az) * std::cos(el) * distance,
                   std::max(target.y + std::sin(el) * distance, 0.02f),
                   target.z + std::cos(az) * std::cos(el) * distance};
    const Vec3 forward = normalize(sub(target, eye));
    const Vec3 right = normalize(cross(forward, Vec3{0, 1, 0}));
    const Vec3 up = cross(right, forward);

    // View matrix (row-major math, stored column-major below).
    const float view[4][4] = {
        {right.x, right.y, right.z, -dot(right, eye)},
        {up.x, up.y, up.z, -dot(up, eye)},
        {-forward.x, -forward.y, -forward.z, dot(forward, eye)},
        {0, 0, 0, 1},
    };
    // Vulkan perspective: Y flipped, depth in [0, 1].
    const float near_plane = std::max(distance - radius * 2.0f, distance * 0.05f);
    const float far_plane = distance + radius * 4.0f;
    const float f = 1.0f / std::tan(fov / 2.0f);
    const float proj[4][4] = {
        {f / aspect, 0, 0, 0},
        {0, -f, 0, 0},
        {0, 0, far_plane / (near_plane - far_plane),
         near_plane * far_plane / (near_plane - far_plane)},
        {0, 0, -1, 0},
    };
    PoseFrame frame;
    for (int col = 0; col < 4; ++col)
        for (int row = 0; row < 4; ++row) {
            float sum = 0;
            for (int k = 0; k < 4; ++k) sum += proj[row][k] * view[k][col];
            frame.mvp[col * 4 + row] = sum;
        }
    const float amount = neutral || !state.enabled ? 0.0f : state.amount;
    frame.pose0 = {amount, state.weights.low, state.weights.high, state.weights.side};
    frame.pose1 = {state.weights.front, state.weights.twist_sign, 0.0f, 1.0f};
    frame.pose2 = {time_seconds, !neutral && state.breath ? 1.0f : 0.0f,
                   static_cast<float>(static_cast<int>(state.display_mode)),
                   std::clamp(state.wire_width_px, 0.25f, 8.0f)};
    return frame;
}

std::array<float, 3> preview_light_direction(float azimuth_deg) {
    // banko.js render(): LIGHT = (.40, .62, .95) normalized, rotated around
    // Y by atan2(dir.x, dir.z) + pi where dir is the camera forward. For a
    // camera at azimuth `az` that angle reduces to `az`, so the light stays
    // fixed relative to the viewer (up and to the right of the shot).
    const Vec3 base = normalize(Vec3{0.40f, 0.62f, 0.95f});
    const float az = rad(azimuth_deg);
    const float c = std::cos(az), s = std::sin(az);
    return {base.x * c + base.z * s, base.y, -base.x * s + base.z * c};
}

PreviewFrame make_preview_frame(const PoseCameraState& state, float radius, float aspect,
                               float time_seconds, bool neutral, float viewport_height_px,
                               float model_height, FaceFeaturePreset face_preset,
                               const std::array<float, 3>& glasses_pivot,
                               bool has_glasses) {
    const PoseFrame pose = make_pose_frame(state, radius, aspect, time_seconds, neutral);
    PreviewFrame frame;
    frame.mvp = pose.mvp;
    frame.pose0 = pose.pose0;
    frame.pose1 = pose.pose1;
    frame.pose2 = pose.pose2;
    const auto light = preview_light_direction(state.azimuth_deg);
    frame.light = {light[0], light[1], light[2], 0.0f};
    // Camera position, same placement as make_pose_frame.
    radius = std::max(radius, 0.05f);
    const float fov = rad(std::clamp(state.fov_deg, 5.0f, 120.0f));
    const float distance = radius / std::sin(fov / 2.0f) * 1.02f
                         * std::clamp(state.distance_scale, 0.2f, 5.0f);
    const float az = rad(state.azimuth_deg);
    const float el = rad(std::clamp(state.elevation_deg, -80.0f, 80.0f));
    frame.camera = {std::sin(az) * std::cos(el) * distance,
                    std::max(state.target_y + std::sin(el) * distance, 0.02f),
                    std::cos(az) * std::cos(el) * distance, 0.0f};
    frame.misc = {std::max(viewport_height_px, 1.0f), 1.0f / std::tan(fov / 2.0f),
                  std::max(model_height, 0.01f), 0.0f};
    // Face features: correction keyed on the effective face yaw -- the
    // camera azimuth minus the head twist the pose deformation applies
    // (0.38 + 0.30 rad at full side weight, pose_deform in the vertex
    // shader), so the SDF correction only handles the residual angle the
    // twist did not already turn toward the camera.
    const float amount = neutral || !state.enabled ? 0.0f : state.amount;
    const float twist_deg = amount * state.weights.side * state.weights.twist_sign
                          * 0.68f * 180.0f / kPi;
    float yaw = state.azimuth_deg - twist_deg;
    while (yaw > 180.0f) yaw -= 360.0f;
    while (yaw < -180.0f) yaw += 360.0f;
    const FaceCorrection corr = face_correction(yaw);
    const FaceFeatureParams& fp = face_feature_params(face_preset);
    frame.face0 = {static_cast<float>(static_cast<int>(state.face_mode)), yaw,
                   corr.fade, corr.iris_parallax};
    frame.face1 = {corr.eye_width[0], corr.eye_width[1],
                   corr.eye_shift[0], corr.eye_shift[1]};
    frame.face2 = {corr.eye_alpha[0], corr.eye_alpha[1],
                   corr.nose_alpha, corr.nose_shift};
    frame.face3 = {corr.nose_length, corr.mouth_width,
                   corr.mouth_shift, corr.mouth_alpha};
    frame.face_uv0 = {fp.eye_offset_u, fp.eye_center_v, fp.eye_half_w, fp.eye_half_h};
    frame.face_uv1 = {fp.iris_radius_u, fp.nose_v, fp.mouth_center_v, fp.mouth_half_w};
    // face_uv2: mouth depth (profile-flattened), displacement scale,
    // lower-face compaction amount / eye-line height (face_feature.h).
    frame.face_uv2 = {fp.mouth_depth * corr.mouth_depth_scale, 1.0f,
                      fp.compact_amount, fp.compact_eye_y};
    frame.face_col0 = {fp.iris_top[0], fp.iris_top[1], fp.iris_top[2], 0.0f};
    frame.face_col1 = {fp.iris_bottom[0], fp.iris_bottom[1], fp.iris_bottom[2], 0.0f};
    // face_col2.w carries the glasses vertical shift (preset eye line).
    frame.face_col2 = {fp.lash[0], fp.lash[1], fp.lash[2],
                       fp.glasses_shift_y * corr.fade};
    frame.face_col3 = {fp.mouth[0], fp.mouth[1], fp.mouth[2], 0.0f};
    frame.face_col4 = {fp.nose[0], fp.nose[1], fp.nose[2], 0.0f};
    // Glasses cheat: only with the SDF face (the painted texture needs
    // no shift -- the glasses already match the painted eyes) and only
    // when the scene actually has glasses materials.
    const bool glasses_on = state.face_mode != FaceFeatureMode::Off
                         && state.glasses_correction && has_glasses;
    frame.glasses0 = {corr.glasses_rot_deg, corr.glasses_scale_x,
                      corr.glasses_shift_x, corr.glasses_push_z};
    frame.glasses1 = {glasses_pivot[0], glasses_pivot[1], glasses_pivot[2],
                      glasses_on ? 1.0f : 0.0f};
    frame.face_eye = {fp.eye_top_power, fp.lash_scale, fp.lash_root_alpha,
                      fp.lash_tip_drop};
    frame.face_eye2 = {fp.eye_tilt, fp.wing_reach, fp.wing_lift, fp.chin_sharp};
    frame.face_eye3 = {fp.iris_glow, fp.pupil_scale, fp.highlight_side,
                       fp.lower_lash};
    // Mj four-point lighting: parameters ride in the frame so a
    // capture can override them; mode 0 keeps the default single
    // camera-linked light bit-identical.
    const MjLightingParams& mj = state.mj_params;
    frame.mj0 = {state.mj_lighting ? 1.0f : 0.0f, time_seconds,
                 static_cast<float>(state.mj_light_mask & kMjLightAll), 0.0f};
    frame.mj1 = {mj.key_dir[0], mj.key_dir[1], mj.key_dir[2],
                 mj.key_intensity};
    frame.mj2 = {mj.key_color[0], mj.key_color[1], mj.key_color[2],
                 mj.window_intensity};
    frame.mj3 = {mj.window_dir[0], mj.window_dir[1], mj.window_dir[2],
                 mj.brooch_intensity};
    frame.mj4 = {mj.brooch_pos[0], mj.brooch_pos[1], mj.brooch_pos[2],
                 mj.brooch_radius};
    frame.mj5 = {mj.brooch_color[0], mj.brooch_color[1],
                 mj.brooch_color[2], mj.brooch_flicker};
    frame.mj6 = {mj.sky_color[0], mj.sky_color[1], mj.sky_color[2],
                 mj.ambient_intensity};
    frame.mj7 = {mj.window_color[0], mj.window_color[1],
                 mj.window_color[2], mj.window_frame_shadow};
    return frame;
}

} // namespace ergo::studio::plugins::asset_import
