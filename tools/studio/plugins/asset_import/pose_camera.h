#pragma once

#include "face_feature.h"

#include <array>
#include <cstddef>
#include <optional>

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

// How the preview surface is drawn. Never renumber existing values, they
// cross to the GPU as floats (pose2.z); append new modes at the end.
enum class PreviewDisplayMode : int {
    Cel = 0,             // normal cel shading (+ outline pass)
    Wireframe = 1,       // barycentric wireframe over a faint face fill,
                         // outline pass disabled
    CelWireframe = 2,    // cel shading with the wireframe overlaid
                         // (+ outline pass)
    FormulaWireframe = 3,  // Eigenloft formula wireframe only
                           // (formula_wireframe.h): no mesh, no outline,
                           // just the reconstructed line segments; the
                           // pose deformation still applies to the lines
};

// Default wireframe line width in screen pixels (constant at any zoom:
// the fragment shader divides barycentric coordinates by their fwidth).
inline constexpr float kPreviewWireWidthPx = 1.0f;

// Stable ids for the capture API (?mode=cel|wire|celwire|formula).
const char* preview_display_mode_id(PreviewDisplayMode mode);
// Japanese label for the window title / logs.
const char* preview_display_mode_name(PreviewDisplayMode mode);
std::optional<PreviewDisplayMode> parse_preview_display_mode(const char* id);
// Capture-API query resolution: a valid ?mode= wins; otherwise the
// compatibility ?wire=1 (wireframe) / ?wire=0 (cel) applies. Empty or
// unrecognised values mean "not specified".
std::optional<PreviewDisplayMode> preview_display_mode_from_query(const char* mode,
                                                                  const char* wire);
// Next mode in the W-key cycle (Cel -> Wireframe -> CelWireframe ->
// FormulaWireframe -> Cel).
PreviewDisplayMode next_preview_display_mode(PreviewDisplayMode mode);
// Pass composition per mode, shared by preview_gpu.cpp and the tests:
// the outline pass runs for cel and cel+wire, not for wireframe alone
// (the barycentric lines already carry the silhouette there) and not for
// the formula mode, which draws no mesh at all -- only formula lines.
bool preview_wireframe_enabled(PreviewDisplayMode mode);  // barycentric lines
bool preview_outline_enabled(PreviewDisplayMode mode);
bool preview_mesh_enabled(PreviewDisplayMode mode);       // triangle passes
bool preview_formula_enabled(PreviewDisplayMode mode);    // formula lines

struct PoseWeights {
    float low = 0;        // ローアングル (camera below the model)
    float high = 0;       // ハイアングル (camera above)
    float side = 0;       // 斜め/真横
    float front = 0;      // 正面
    float twist_sign = 1; // +1 camera on the model's left (+X), -1 on the right
};

// Mj (Majyuyo) indoor-scene four-point lighting, an opt-in mode on top
// of the default single camera-linked light (which stays bit-identical
// when this is off). The scene premise: a window in front of the
// character (camera side, +Z) letting in daylight, so the front fill
// and the ambient are both window daylight -- a soft, broad area-light
// feel in a daylight colour, with a light window-frame shadow -- plus
// a directional key from above and a flame brooch worn at the bow-tie centre
// acting as a warm flickering point light. Directions/positions are
// scene-fixed in normalized model space (feet y=0, head top y=1, front
// +Z), not camera-linked: orbiting the camera moves around the room.
// Colours are linear. The shading formula lives in preview_shading.h
// (mj_lighting_factor), mirrored in asset_preview.frag and the capture
// Python; the parameters ride in PreviewFrame (mj0..mj7) so captures
// can override them per shot.
struct MjLightingParams {
    // 1. Directional key from above (主光), slightly front-right.
    std::array<float, 3> key_dir{0.34f, 0.86f, 0.38f};  // toward light
    float key_intensity = 0.48f;
    std::array<float, 3> key_color{1.00f, 0.96f, 0.90f};
    // 2. Flame brooch point light at the centre of the bow tie (the
    //    grey metal disc above the knot is the brooch body; the flame
    //    sits at the knot centre). Banko v5 knot measured at model
    //    (0, 1.252, 0.095) m, i.e. normalized (0, 0.793, 0.060).
    //    Closer to the neck than a chest-front placement, so the
    //    radius/intensity are trimmed to keep the under-jaw warmth
    //    without washing the face.
    std::array<float, 3> brooch_pos{0.0f, 0.793f, 0.060f};
    float brooch_radius = 0.15f;  // attenuation knee, normalized units
    float brooch_intensity = 0.70f;
    std::array<float, 3> brooch_color{1.00f, 0.40f, 0.11f};  // flame
    float brooch_flicker = 1.0f;  // 0 = steady flame
    // 3. Window daylight fill from the front (リフ光): broad wrap
    //    diffuse from front-left-up, daylight colour, soft frame bars.
    std::array<float, 3> window_dir{-0.42f, 0.34f, 0.84f};  // toward window
    float window_intensity = 0.40f;
    std::array<float, 3> window_color{0.86f, 0.93f, 1.05f};  // daylight
    float window_frame_shadow = 0.16f;  // frame-bar dimming of the fill
    // 4. Hemisphere ambient, mostly from above (window daylight
    //    bouncing in the room): sky colour from up, warm dim ground.
    std::array<float, 3> sky_color{0.78f, 0.86f, 1.00f};
    float ambient_intensity = 0.22f;
};
// Light mask bits (PreviewFrame mj0.z, ?lights=): each point can be
// switched alone for contribution checks.
inline constexpr unsigned kMjLightKey = 1u;
inline constexpr unsigned kMjLightBrooch = 2u;
inline constexpr unsigned kMjLightWindow = 4u;
inline constexpr unsigned kMjLightAmbient = 8u;
inline constexpr unsigned kMjLightAll = 15u;
// Capture API (?light=mj|off): empty/unrecognised = not specified.
std::optional<bool> parse_mj_lighting(const char* text);
// Capture API (?lights=0..15): per-light mask override.
std::optional<unsigned> parse_mj_light_mask(const char* text);

struct PoseCameraState {
    float azimuth_deg = 45;    // 0 = front (+Z), +90 = model's left side (+X)
    float elevation_deg = 25;  // + = looking down, - = looking up
    float fov_deg = 35;
    float distance_scale = 1;  // multiplies the fit-to-model distance
    float target_y = 0.52f;    // look-at height in normalized space
    float amount = 1;          // deformation strength, 0 = off
    bool enabled = true;
    bool breath = true;
    // Display mode and wireframe line width; independent of the pose
    // deformation, so wireframe combines with any pose/preset.
    PreviewDisplayMode display_mode = PreviewDisplayMode::Cel;
    float wire_width_px = kPreviewWireWidthPx;
    // Procedural face features (face_feature.h). Default Off: the painted
    // texture renders exactly as before, catalog thumbnails included.
    // F key / ?face=1 turns the fragment SDF face on, T / ?face=2 adds
    // tessellation displacement (with fragment fallback).
    FaceFeatureMode face_mode = FaceFeatureMode::Off;
    // Preset override; nullopt = the scene's guessed preset.
    std::optional<FaceFeaturePreset> face_preset;
    // Glasses cheat (face_feature.h): shift/rotate the glasses frame
    // with yaw so it stays on the SDF eyes. On by default, but only
    // ever applies while face_mode is on. G key / ?glasses=0|1.
    bool glasses_correction = true;
    // Mj four-point lighting (MjLightingParams above). Default off:
    // the single camera-linked light renders exactly as before.
    // L key / ?light=mj|off, ?lights=0..15 for the per-light mask.
    bool mj_lighting = false;
    unsigned mj_light_mask = kMjLightAll;
    MjLightingParams mj_params{};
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
    // time_seconds, breath, display mode (PreviewDisplayMode as float),
    // wireframe line width px. The mode/width ride along even for neutral
    // frames: neutral zeroes the deformation, not the display mode.
    std::array<float, 4> pose2{};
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
    std::array<float, 4> pose2{};   // as PoseFrame::pose2
    std::array<float, 4> light{};   // xyz: light direction (normalized), w: 0
    std::array<float, 4> camera{};  // xyz: camera position (normalized space)
    // x: viewport height px, y: projection[1][1] magnitude,
    // z: model height in metres (outline real-size cap), w: sRGB encode flag
    std::array<float, 4> misc{};
    // Procedural face features (face_feature.h). The correction is
    // interpolated from the sector table on the CPU (face_correction) so
    // the shader and the CPU mirror share one set of numbers; the shader
    // only evaluates the SDF layers. Appended after the original block:
    // shaders that declare only the prefix (formula lines) keep working.
    std::array<float, 4> face0{};     // mode, effective yaw deg, fade, iris parallax (signed UV)
    std::array<float, 4> face1{};     // eye width [u<.5, u>.5], eye centre shift [u<.5, u>.5]
    std::array<float, 4> face2{};     // eye alpha [u<.5, u>.5], nose alpha, nose shift
    std::array<float, 4> face3{};     // nose length, mouth width, mouth shift, mouth alpha
    std::array<float, 4> face_uv0{};  // eye offset u, eye centre v, eye half w, eye half h
    std::array<float, 4> face_uv1{};  // iris radius u, nose v, mouth centre v, mouth half w
    std::array<float, 4> face_uv2{};  // mouth depth, displacement scale, compact amount, compact eye y
    std::array<float, 4> face_col0{}; // iris top rgb (linear)
    std::array<float, 4> face_col1{}; // iris bottom rgb
    std::array<float, 4> face_col2{}; // lash rgb
    std::array<float, 4> face_col3{}; // mouth rgb
    std::array<float, 4> face_col4{}; // nose rgb
    // Glasses cheat (face_feature.h), appended like the face block.
    std::array<float, 4> glasses0{};  // rot deg (signed), scale x, shift x, push z
    std::array<float, 4> glasses1{};  // pivot xyz (normalized), enabled flag
    // Eyeliner shape (face_feature.h FaceFeatureParams): eye top
    // superellipse power, lash band scale, lash root alpha, lash tip
    // alpha drop. Appended; prefix-declaring shaders keep working.
    std::array<float, 4> face_eye{};
    // Fox-eye shape (face_feature.h): tsurime shear (v per eye half
    // width), wing tip reach (eye half widths), wing tip extra rise
    // (eye half heights), front chin-sharpening amount. Appended
    // like face_eye.
    std::array<float, 4> face_eye2{};
    // Iris interior (face_feature.h): lower-iris glow strength,
    // pupil scale, main-highlight side (signed iris radii, + =
    // outer), lower-lash stroke strength. Appended like face_eye.
    std::array<float, 4> face_eye3{};
    // Mj four-point lighting (MjLightingParams), appended like the
    // face block; prefix-declaring shaders keep working.
    std::array<float, 4> mj0{};  // mode (0 off, 1 on), time s, light mask, -
    std::array<float, 4> mj1{};  // key dir xyz, key intensity
    std::array<float, 4> mj2{};  // key colour rgb, window intensity
    std::array<float, 4> mj3{};  // window dir xyz, brooch intensity
    std::array<float, 4> mj4{};  // brooch pos xyz, brooch radius
    std::array<float, 4> mj5{};  // brooch colour rgb, flicker amount
    std::array<float, 4> mj6{};  // sky colour rgb, ambient intensity
    std::array<float, 4> mj7{};  // window colour rgb, frame shadow amount
};
static_assert(sizeof(PreviewFrame) == 560, "std140 frame block layout");

// Light direction for a camera azimuth, matching banko.js: base direction
// (.40, .62, .95) normalized, rotated around Y with the camera so the light
// stays up and to the viewer's right.
std::array<float, 3> preview_light_direction(float azimuth_deg);

// `face_preset` is the resolved preset (state override or the scene's
// guess); it only matters when state.face_mode is not Off. The glasses
// pivot/has_glasses come from the scene (preview_scene.h); the cheat is
// enabled only with the SDF face on and state.glasses_correction set.
PreviewFrame make_preview_frame(const PoseCameraState& state, float radius, float aspect,
                               float time_seconds, bool neutral, float viewport_height_px,
                               float model_height,
                               FaceFeaturePreset face_preset = FaceFeaturePreset::Generic,
                               const std::array<float, 3>& glasses_pivot = {0, 0.89f, 0},
                               bool has_glasses = false);

// CPU mirror of the vertex-shader deformation, in normalized model space.
std::array<float, 3> pose_deform_cpu(const std::array<float, 3>& point,
                                     const PoseWeights& weights, float amount,
                                     bool breath, float time_seconds);

} // namespace ergo::studio::plugins::asset_import
