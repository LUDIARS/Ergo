#pragma once

#include <array>
#include <optional>

namespace ergo::studio::plugins::asset_import {

// Procedural face features for the Visus preview: the painted eyes / nose /
// mouth in the face texture are masked back to skin and redrawn with SDF
// layers in the fragment shader (asset_preview.frag), optionally with
// tessellation displacement around the features
// (asset_preview_face.tesc/.tese). This header + face_feature.cpp are the
// CPU side of that contract -- sector table, correction interpolation, SDF
// shading and displacement -- with the same formulas as the GLSL, so tests
// pin the math and a CPU capture mirror can render the identical face.
// No Pictor/GLFW dependency.
//
// Method (new combination of published techniques; no code copied, only the
// approaches are referenced):
//  - Camera-relative perspective correction of the face so features keep
//    their drawn proportions as the camera orbits, in the spirit of
//    reiware's camera-based perspective correction for toon faces.
//  - Anime-eye parallax (the iris slides slightly toward the camera) and
//    SDF face shading, after vidar.games' write-ups on anime eyes / SDF
//    face shadows.
//  - Nose as a point that grows into a line and mouth width compensation,
//    after the Face Shader of StarRailNPRShader (nose line / mouth width
//    handling in its face pass).
//  - The eye built from stacked SDF layers (opening, sclera, iris, pupil,
//    highlight, lash), after andrewtdiz/anime-pilot's face.md notes.
//  - Angle-keyed correction parameters interpolated between keys, the same
//    idea as Live2D's angle parameters / keyforms, here a yaw sector table.
//
// Sector table: the face is divided around Y into 36 sectors of 10 degrees;
// the front 18 sectors (yaw -90..+90, yaw 0 = camera in front of the face,
// + = camera on the model's left, +X, matching PoseCameraState azimuth)
// carry correction parameters. ASSUMPTION (user direction): the face is
// left/right symmetric, so the table is defined for one side only -- 9 keys
// at yaw 0..80 in 10-degree steps -- and mirrored to the other side,
// giving the 18 front sectors. Verification shots are likewise 9 (half of
// 18) on Banko v5. If a model ever needs an asymmetric face, the table
// grows a second side; face_correction() is the only place that mirrors.
//
// UV convention (measured on banko_v5.glb face texture, 2048x2048,
// cylindrical unwrap): u = 0.5 is the face centre line, v grows downward
// (glTF). Feature boxes: eyes u 0.239-0.407 / 0.593-0.761, v 0.580-0.694
// (painted centres u = 0.5 -/+ 0.177, v = 0.637; the Banko preset
// draws the SDF eyes slightly closer together, offset 0.171, and the
// glasses frame is narrowed by kGlassesBaseScaleX to stay centred on
// them); nose u 0.496-0.506,
// v 0.740-0.764 (centre v = 0.752); mouth u 0.451-0.548, v 0.841-0.858
// (centre v = 0.850). The Banko preset then compacts the vertical
// layout against the long-face (horse-face) read: eyes 0.004 v lower,
// nose 0.008 v and mouth 0.012 v higher (eye-mouth span 0.213 ->
// 0.197 v, about 4mm), plus a lower-face vertex lift
// (compact_amount) that raises the chin ~5mm so the jaw itself reads
// shorter, not just the features on it. Presets carry the measured
// layout; the generic
// preset is the same layout with neutral colours, for models whose face
// unwrap follows the same convention.
//
// The face UV range is shared with the back of the head and the ears, so
// features must only draw on the front surface: callers pass a front
// factor (1 on the face front, 0 on back/ears; the shaders derive it from
// the model-space z of the vertex, front = +Z) and it multiplies the
// sector fade. Without it the SDF eyes would also appear on the back of
// the head wherever the shared UVs land.

// Off = painted texture as before (default; existing rendering and catalog
// thumbnails are unchanged). Fragment = SDF face in the fragment shader
// only, works on any Vulkan device. Tessellated = additionally subdivide
// face patches and displace them (eyelid bulge, nose ridge); falls back to
// Fragment when the device/pipeline cannot tessellate (preview_gpu.cpp).
// Never renumber: values cross to the GPU as floats (frame.face0.x).
enum class FaceFeatureMode : int {
    Off = 0,
    Fragment = 1,
    Tessellated = 2,
};

// Which measured layout/colour set to use. Auto resolves from the model
// file name hint in PreviewScene (preview_mesh.cpp); unknown models get
// Generic.
enum class FaceFeaturePreset : int {
    Generic = 0,
    Banko = 1,
    Suihime = 2,
};

// Capture-API / key parsing. ?face=1|on|fragment, ?face=2|tess,
// ?face=0|off; anything else (including empty) means "not specified".
std::optional<FaceFeatureMode> parse_face_feature_mode(const char* text);
const char* face_feature_mode_id(FaceFeatureMode mode);
const char* face_feature_mode_name(FaceFeatureMode mode);  // Japanese, title/logs
// ?facepreset=generic|banko|suihime; empty/unrecognised = not specified.
std::optional<FaceFeaturePreset> parse_face_feature_preset(const char* text);
// ?glasses=1|on / ?glasses=0|off: the glasses cheat (below) on its own.
// It only ever applies while the SDF face is on -- with the painted
// texture the glasses already sit where the model put them.
std::optional<bool> parse_glasses_correction(const char* text);
// Resolve Auto-style selection: a file-name hint containing "banko" or
// "suihime" picks that preset, anything else Generic.
FaceFeaturePreset face_preset_for_hint(const char* model_hint);

// Per-model face layout in face-texture UV space + feature colours (linear
// RGB, like PreviewMaterial). Colours sampled from the v5 face textures.
struct FaceFeatureParams {
    float eye_offset_u = 0.177f;   // |u - 0.5| of each eye centre
    float eye_center_v = 0.637f;
    float eye_half_w = 0.082f;     // opening ellipse radii (UV)
    float eye_half_h = 0.057f;
    float iris_radius_u = 0.034f;  // iris ellipse x radius; y is *1.25
    // Upper-lid (eyeliner) shape, per preset so a model's line can be
    // tuned without touching the others: eye_top_power is the
    // superellipse exponent of the opening's top half (2 = ellipse;
    // higher flattens the top edge toward a straighter line, corners
    // dropping more sharply). lash_scale multiplies the upper-lash
    // band thickness and wing root radius; lash_root_alpha /
    // lash_tip_drop grade the lash alpha root -> tip (translucency at
    // the tips is kept by the drop). Defaults are the shared look;
    // only the Banko preset overrides them (thicker, straighter
    // eyeliner fitted to Banko, user judgement 2026-12-31; Suihime
    // keeps the defaults unchanged). eye_tilt is the tsurime shear
    // (v per eye half width, outer corner up); wing_reach /
    // wing_lift place the lash-wing tip (x in eye half widths,
    // extra rise in eye half heights) so a preset can sharpen the
    // outer corner into a fox-eye flick.
    float eye_top_power = 2.0f;
    float lash_scale = 1.0f;
    float lash_root_alpha = 0.97f;
    float lash_tip_drop = 0.37f;
    float eye_tilt = 0.013f;
    float wing_reach = 1.02f;
    float wing_lift = 0.18f;
    // Iris interior (per preset, same reasoning): iris_glow is the
    // strength of the pale lower-iris band, pupil_scale multiplies
    // the pupil ellipse, highlight_side places the main highlight
    // (signed eye half widths from the iris centre, + = outer rim,
    // - = inner), lower_lash is the strength of the sparse short
    // lower-lash strokes below the lower lid (0 = none). Defaults
    // are the shared look; Banko overrides them for the dignified
    // ("rin to shita") eye redrawn from the CLIP STUDIO reference
    // (clipstudio.net/oekaki/archives/152284, user judgement
    // 2027-01-01). Travel in frame.face_eye3.
    float iris_glow = 0.30f;
    float pupil_scale = 1.0f;
    float highlight_side = -0.38f;
    float lower_lash = 0.0f;
    float nose_v = 0.752f;         // nose point/line centre (measured box)
    float mouth_center_v = 0.850f;
    float mouth_half_w = 0.048f;
    float mouth_depth = 0.010f;    // smile-arc sag at the centre (UV v)
    float skin[3] = {0.982f, 0.807f, 0.701f};       // mask fill if no material base
    float iris_top[3] = {0.10f, 0.03f, 0.05f};
    float iris_bottom[3] = {0.45f, 0.18f, 0.22f};
    float lash[3] = {0.05f, 0.015f, 0.03f};
    float mouth[3] = {0.35f, 0.10f, 0.09f};
    float nose[3] = {0.67f, 0.27f, 0.24f};          // skin-line tone
    // Lower-face compaction (vertex lift, normalized model units):
    // vertices below compact_eye_y are lifted by compact_amount *
    // (eye_y - y), windowed so the lift peaks at the chin (eye_y -
    // 0.057) and fades out into the neck below it. 0 = off (generic /
    // Suihime); Banko uses it against the long-face read.
    float compact_amount = 0.0f;
    float compact_eye_y = 0.890f;   // normalized eye-line height
    // Front chin sharpening (vertex deform, normalized units): while
    // the camera is near the front, jaw vertices below the mouth are
    // pulled toward the centre line (fraction chin_sharp at the jaw
    // sides) and the chin tip drops a touch, so the round modelled
    // chin reads sharp from the front without changing the model.
    // Fades out by |yaw| 50 so diagonal/profile keep the modelled
    // jaw. 0 = off (generic / Suihime); Banko 0.14 (user judgement
    // 2027-01-01, fitted on yaw-0 shots: 0.10 subtle, 0.18 too
    // pointy/long). Travels in frame.face_eye2.w.
    float chin_sharp = 0.0f;
    // Glasses vertical shift (normalized units) so the frame follows
    // the SDF eye line when a preset moves it (Banko eyes sit 0.004 v
    // lower than painted, about 1.1mm).
    float glasses_shift_y = 0.0f;
};

const FaceFeatureParams& face_feature_params(FaceFeaturePreset preset);

// Base glasses-frame width scale, applied at every yaw while the SDF
// face is on (on top of the sector table's glasses_scale_x). The SDF
// eyes sit closer together than the painted ones (Banko eye offset
// 0.177 -> 0.171 u, ~1.6mm per eye); narrowing the frame by this
// factor moves each lens centre inward by the same amount, so the
// front lens/eye offset does not grow. Fades out with the feature
// set toward the back of the head.
inline constexpr float kGlassesBaseScaleX = 0.972f;

// One side of the sector table (see the symmetry assumption above). Shifts
// are UV magnitudes toward the camera side; face_correction() signs them.
struct FaceSector {
    float yaw_deg;          // 0, 10, ..., 80
    float far_eye_width;    // opening width scale, far eye (>= 1: counters
                            // foreshortening so it does not crush shut)
    float near_eye_width;   // opening width scale, near eye (< 1: measured
                            // on Banko v5 the near eye *stretches* -- 73px
                            // front to 116.5px at yaw 40, 1.60x, as its
                            // outer corner wraps around the head -- so the
                            // correction narrows it)
    float far_eye_shift;    // far eye centre shift toward the nose/camera,
                            // onto the surface still visible (the far eye
                            // collapses and is occluded from yaw 60)
    float near_eye_shift;   // near eye centre shift toward the camera
                            // (negative = pulled back toward the nose)
    float far_eye_alpha;    // far eye fades as the nose occludes it
    float nose_alpha;       // strongest from the front, fading as the nose
                            // is absorbed into the profile silhouette
    float nose_shift;       // nose line shift toward the camera (small: the
                            // centre line rotating away is natural)
    float nose_len;         // nose line length multiplier (point -> line)
    float mouth_width;      // partial 1/cos compensation, capped
    float mouth_shift;      // mouth centre shift toward the camera
    float mouth_alpha;      // profile: small and faded
    float iris_parallax;    // iris slide toward the camera (UV)
    // Glasses cheat, same sector keys: the SDF eyes move (far eye toward
    // the nose, near eye narrowed), so unshifted glasses drift off the
    // eyes as yaw grows -- measured on Banko v5, lens centre vs SDF eye
    // centre is -29.5px (far) / -21.5px (near) at yaw 40, 512px face
    // close-up, i.e. both lenses sit screen-left of the eyes. Rotating
    // the glasses around a vertical axis near the ear line (pivot from
    // the glasses bounds, preview_scene.h) toward the camera carries
    // the whole frame to the camera side, brings the far lens forward
    // off the cheek and keeps the temple ends near the ears; a slight
    // x-scale counters the lens separation the rotation opens up, and a
    // small forward push stops the bridge sinking into the nose. From
    // yaw 60 the keys return to identity: in profile the modelled
    // glasses position reads better than the cheat (user judgement on
    // the yaw 60-80 shots), and the 50 -> 60 segment interpolates the
    // cheat back out smoothly.
    float glasses_rot_deg;  // cheat rotation toward the camera (deg)
    float glasses_scale_x;  // frame width scale about the pivot
    float glasses_push;     // forward (+Z) push, normalized model units
};

// The 9 half-table keys, yaw 0..80. Exposed for tests / CPU mirror.
const std::array<FaceSector, 9>& face_sectors();

// Interpolated, signed correction for a camera yaw (degrees, 0 = front,
// + = camera on the model's left). Left/right here are UV sides: the eye
// at u < 0.5 ("left" in UV) is the model's right eye. Beyond |yaw| = 80
// the last key is held and `fade` ramps the whole feature set out by
// |yaw| = 100 (back of the head keeps the painted texture).
struct FaceCorrection {
    float yaw_deg = 0;
    float fade = 1;               // global feature alpha
    float eye_width[2] = {1, 1};  // [0] u<0.5 eye, [1] u>0.5 eye
    float eye_shift[2] = {0, 0};  // signed UV u shift of each eye centre
    float eye_alpha[2] = {1, 1};
    float nose_alpha = 0;
    float nose_shift = 0;         // signed UV u
    float nose_length = 0;        // UV v length of the nose line (0 = point)
    float mouth_width = 1;
    float mouth_shift = 0;        // signed UV u
    float mouth_alpha = 1;
    float mouth_depth_scale = 1;  // smile-arc sag scale: flattens toward
                                  // profile so the lips read closed (one
                                  // line) instead of an open gap
    float iris_parallax = 0;      // signed UV u, applied to both irises
    // Glasses cheat (signed for the camera side; identity at yaw 0 and
    // faded out with the rest of the feature set toward the back).
    float glasses_rot_deg = 0;    // + turns the frame toward +X
    float glasses_scale_x = 1;
    float glasses_shift_x = 0;    // signed, normalized model units
    float glasses_shift_y = 0;    // normalized model units (preset eye line)
    float glasses_push_z = 0;     // normalized model units, +Z forward
    float chin_front = 1;         // front factor for chin sharpening:
                                  // 1 at yaw 0, 0 from |yaw| 50
};

FaceCorrection face_correction(float yaw_deg);

// CPU mirror of the vertex-shader glasses transform (asset_preview.vert):
// scale x about the pivot, rotate around the vertical axis through the
// pivot (positive rot turns the frame front toward +X, the camera side
// at +yaw), then translate. Point/pivot are normalized model space.
// Identity when the correction is (yaw 0 / faded out), so the glasses
// sit exactly where the model put them from the front.
std::array<float, 3> glasses_transform(const std::array<float, 3>& point,
                                       const std::array<float, 3>& pivot,
                                       const FaceCorrection& correction);
// Direction version for normals / outline normals (rotation only; the
// x-scale is close enough to 1 that ignoring it beats renormalizing a
// sheared normal, and the shader does the same).
std::array<float, 3> glasses_rotate_direction(const std::array<float, 3>& dir,
                                              const FaceCorrection& correction);

// CPU mirror of the vertex-shader lower-face compaction
// (asset_preview.vert / .tese): vertical lift in normalized model
// units for a face-material vertex at height y. Peaks at the chin,
// zero at/above the eye line and fading into the neck; scaled by the
// correction fade so the back of the head keeps the modelled jaw.
float face_compact_offset_y(float y, const FaceFeatureParams& params,
                            const FaceCorrection& correction);

// CPU mirror of the vertex-shader front chin sharpening
// (asset_preview.vert / .tese): pull jaw vertices toward the centre
// line and drop the chin tip, windowed below the mouth and faded by
// correction.chin_front. Point is normalized model space; identity
// when params.chin_sharp is 0 or the camera is off the front.
std::array<float, 3> face_chin_sharp_transform(
    const std::array<float, 3>& point, const FaceFeatureParams& params,
    const FaceCorrection& correction);

// --- SDF primitives (identical formulas in asset_preview.frag) ------------
// Approximate signed distance to an axis-aligned ellipse (Inigo Quilez's
// iq ellipse approximation); negative inside.
float sd_ellipse(float px, float py, float rx, float ry);
// Signed distance to segment a-b.
float sd_segment(float px, float py, float ax, float ay, float bx, float by);
// Distance to the mouth smile arc: parabola y = depth*(1-(x/half_w)^2) for
// |x| <= half_w (v-down space, centre sags down), endpoint distance
// outside. p is relative to the arc centre.
float sd_mouth_arc(float px, float py, float half_w, float depth);

// Hair strand groove shading (asset_preview.frag mirror): hair UV is
// cylindrical (u = angle / 2pi, v grows down the hair), so lock
// partings are a periodic function of u with a slow v drift following
// the hair flow. 36 strands around the full circle is about one groove
// per modelled lock. Returns {brightness multiplier, groove alpha
// toward the material line colour}; per-strand brightness varies by a
// hash of the strand id so neighbouring locks separate even where no
// groove line lands. Strength grows downward (tips split more than
// the crown). Applied only while the SDF face is on, so the default
// painted rendering is unchanged.
std::array<float, 2> hair_strand(float u, float v);

// CPU mirror of the fragment-shader face pass: given the sampled texel and
// the material skin colour (both linear RGB), return the base colour the
// cel shading should use -- painted features masked to skin inside the
// feature regions, SDF features composited over. Outside the regions (or
// when correction.fade * front is 0) the texel is returned unchanged.
// `front` is the front-surface factor described above (1 = face front).
std::array<float, 3> face_feature_shade(float u, float v,
                                        const std::array<float, 3>& texel,
                                        const std::array<float, 3>& skin,
                                        const FaceFeatureParams& params,
                                        const FaceCorrection& correction,
                                        float front = 1.0f);

// CPU mirror of the tessellation-evaluation displacement: height in
// normalized model units to push the vertex along its normal (eyelid
// bulge, slight iris recess, nose-bridge ridge, mouth lift). 0 outside
// the feature regions.
float face_displacement(float u, float v, const FaceFeatureParams& params,
                        const FaceCorrection& correction, float front = 1.0f);

// Tessellation level for a face patch from its UV span: patches outside
// the feature band stay at 1 (no subdivision); inside, level grows with
// the patch's UV size so displacement detail is roughly uniform.
float face_tess_level(float u_min, float u_max, float v_min, float v_max,
                      const FaceFeatureParams& params);

} // namespace ergo::studio::plugins::asset_import
