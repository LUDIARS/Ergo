#pragma once

#include <array>
#include <cstddef>

namespace ergo::studio::plugins::asset_import {

// Camera-linked pose deformation for the Visus model preview.
//
// The preview mesh is normalized before it reaches the GPU: XZ centred on the
// origin, feet at y=0, head top at y=1 (see preview_mesh.cpp). The vertex
// shader (asset_preview.vert) deforms vertices in that space according to
// where the camera is, so the model reads as posed for the current shot:
//   low angle   -> legs stretch, chest opens, head pulls back
//   high angle  -> body compresses, head is emphasized
//   diagonal/side -> upper body twists toward the camera, head turns further
//   front       -> shoulders widen, contrapposto weight shift
// This header is the CPU side of that contract: camera state, presets, the
// azimuth/elevation -> weight mapping, weight smoothing, the MVP matrix and
// the push-constant block. pose_deform_cpu() mirrors the GLSL exactly and is
// what the tests pin down. No Pictor/GLFW dependency, so it builds and tests
// anywhere.

struct PoseWeights {
    float low = 0;        // ローアングル (camera below the model)
    float high = 0;       // ハイアングル (camera above)
    float side = 0;       // 斜め/真横
    float front = 0;      // 正面
    float twist_sign = 1; // +1 camera on the model's left (+X), -1 on the right
};

struct PoseCameraState {
    float azimuth_deg = 45;    // 0 = front (+Z), +90 = model's left side (+X)
    float elevation_deg = 25;  // + = looking down, - = looking up
    float fov_deg = 35;
    float distance_scale = 1;  // multiplies the fit-to-model distance
    float target_y = 0.52f;    // look-at height in normalized space
    float amount = 1;          // deformation strength, 0 = off
    bool enabled = true;
    bool breath = true;
    PoseWeights weights{};     // smoothed weights actually sent to the GPU
};

struct PosePreset {
    const char* id;
    const char* name;  // Japanese label for the window title / logs
    float azimuth_deg;
    float elevation_deg;
    float fov_deg;
    float distance_scale;
    float target_y;
};

// 正面ヒーロー / ローアングル煽り / ハイアングル見下ろし / 斜め45° /
// 真横プロフィール / 背面. Wide FOV for the low hero shot, telephoto for
// the profile, matching how the pose deformation is tuned.
const std::array<PosePreset, 6>& pose_presets();
const PosePreset* find_pose_preset(const char* id);
void apply_pose_preset(PoseCameraState& state, const PosePreset& preset);

// Instantaneous (unsmoothed) weights for a camera direction.
PoseWeights pose_weights_for(float azimuth_deg, float elevation_deg);

// Exponential approach of `weights` toward `target` (frame-rate independent).
void smooth_pose_weights(PoseWeights& weights, const PoseWeights& target, float dt_seconds);

// Human-readable name of the dominant pose, for the window title.
const char* pose_name(const PoseWeights& weights, bool enabled, float amount);

// Push-constant block shared with asset_preview.vert. Keep the layout in sync
// with the shader: mat4 mvp; vec4 pose0; vec4 pose1; vec4 pose2.
struct PoseFrame {
    std::array<float, 16> mvp{};    // column-major, Vulkan clip space
    std::array<float, 4> pose0{};   // amount, low, high, side
    std::array<float, 4> pose1{};   // front, twist_sign, min_y, max_y
    std::array<float, 4> pose2{};   // time_seconds, breath, 0, 0
};
static_assert(sizeof(PoseFrame) == 112, "push constants must stay under the 128 byte guarantee");

// Build the frame for a model whose bounding sphere (around (0, 0.5, 0) in
// normalized space) has the given radius. With neutral=true the deformation
// is zeroed (used for catalog thumbnails so they stay comparable).
PoseFrame make_pose_frame(const PoseCameraState& state, float radius, float aspect,
                          float time_seconds, bool neutral = false);

// Full per-frame uniform block for the cel-shaded preview (asset_preview.*).
// PoseFrame above stays as the deformation subset; this adds what the
// reference viewer (banko.js) shading needs: the light direction (rotated
// with the camera azimuth, as in banko.js render()), the camera position in
// normalized model space (view direction for rim / crystal), and the values
// the outline pass needs to keep a constant screen-space width.
// std140 layout; keep in sync with the shader's Frame block.
struct PreviewFrame {
    std::array<float, 16> mvp{};    // column-major, Vulkan clip space
    std::array<float, 4> pose0{};   // amount, low, high, side
    std::array<float, 4> pose1{};   // front, twist_sign, min_y, max_y
    std::array<float, 4> pose2{};   // time_seconds, breath, 0, 0
    std::array<float, 4> light{};   // xyz: light direction (normalized), w: 0
    std::array<float, 4> camera{};  // xyz: camera position (normalized space)
    // x: viewport height px, y: projection[1][1] magnitude,
    // z: model height in metres (outline real-size cap), w: sRGB encode flag
    std::array<float, 4> misc{};
};
static_assert(sizeof(PreviewFrame) == 160, "std140 frame block layout");

// Light direction for a camera azimuth, matching banko.js: base direction
// (.40, .62, .95) normalized, rotated around Y with the camera so the light
// stays up and to the viewer's right.
std::array<float, 3> preview_light_direction(float azimuth_deg);

PreviewFrame make_preview_frame(const PoseCameraState& state, float radius, float aspect,
                               float time_seconds, bool neutral, float viewport_height_px,
                               float model_height);

// CPU mirror of the vertex-shader deformation, in normalized model space.
std::array<float, 3> pose_deform_cpu(const std::array<float, 3>& point,
                                     const PoseWeights& weights, float amount,
                                     bool breath, float time_seconds);

} // namespace ergo::studio::plugins::asset_import
