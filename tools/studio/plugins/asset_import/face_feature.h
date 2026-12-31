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
// (centres u = 0.5 -/+ 0.177, v = 0.637); nose u 0.496-0.506,
// v 0.740-0.764 (centre v = 0.752); mouth u 0.451-0.548, v 0.841-0.858
// (centre v = 0.850). Presets carry the measured layout; the generic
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
};

const FaceFeatureParams& face_feature_params(FaceFeaturePreset preset);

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
    float iris_parallax = 0;      // signed UV u, applied to both irises
};

FaceCorrection face_correction(float yaw_deg);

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
