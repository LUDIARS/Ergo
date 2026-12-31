#pragma once

#include "pose_camera.h"
#include "preview_scene.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace ergo::studio::plugins::asset_import {

// CPU mirror of the banko.js fragment shader (the reference viewer's cel
// shading), so tests can pin the look and the GPU shader can be checked
// against it. Header-only, no Pictor dependency.
//
// Spaces: banko.js shades with a view-space normal against a light vector
// that is rotated to follow the camera azimuth; only the relative angles
// matter, so here normal, view_dir and light_dir are all world space.
// light_dir points *toward* the light and must be normalized (banko.js
// uL). view_dir points from the surface toward the camera.
//
// The shadow-map term (RECV / getShadowMask) is not mirrored: the preview
// has no shadow map, so s is the pure cel term.
//
// Returns linear RGB (banko.js writes linear and lets colorspace_fragment
// convert); sRGB conversion is the caller's job. Alpha is not returned:
// the fragment alpha is material.alpha for every branch.
//
// The procedural SDF face (face_feature.h) replaces the texel before this
// shading in the fragment shader; a CPU mirror should run
// face_feature_shade() on ShadeInput::texel first when the face is on.

struct ShadeInput {
    float normal[3] = {0, 0, 1};    // world, need not be unit
    float view_dir[3] = {0, 0, 1};  // surface -> camera, need not be unit
    float color[4] = {1, 1, 1, 1};  // vertex colour, linear; .a shifts shade
    float texel[3] = {1, 1, 1};     // sampled texture, linear; used only
                                    // when material.texture >= 0
    bool front_facing = true;
    // Quality pass (Elegantia G13/G16/G26, asset_preview.frag): skin
    // contact shadow + warm translucency, hair sheen. On only while
    // the SDF face is on, so the default painted look is unchanged.
    bool quality = false;
};

namespace preview_shading_detail {

inline float clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }

// GLSL smoothstep.
inline float smoothstep(float edge0, float edge1, float x) {
    const float t = clamp01((x - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}

struct Vec3 { float x, y, z; };
inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 normalize(Vec3 v) {
    const float len = std::sqrt(dot(v, v));
    return len > 1e-12f ? Vec3{v.x / len, v.y / len, v.z / len} : Vec3{0, 0, 0};
}

} // namespace preview_shading_detail

inline std::array<float, 3> shade_preview_pixel(const PreviewMaterial& material,
                                                const ShadeInput& input,
                                                const float light_dir[3]) {
    using namespace preview_shading_detail;
    const Vec3 light{light_dir[0], light_dir[1], light_dir[2]};
    // banko.js: vec3 c = uBase; #ifdef TEX c = texture(uMap, vUv2).rgb;
    const float* c = material.texture >= 0 ? input.texel : material.base;

    if (material.crystal) {
        // CRYSTAL branch: vertex colour is the body colour, base/texel are
        // ignored. vec3(.10,.62,.42) fresnel tint, vec3(.85,1.,.9) specular.
        Vec3 n = normalize({input.normal[0], input.normal[1], input.normal[2]});
        const Vec3 v = normalize({input.view_dir[0], input.view_dir[1], input.view_dir[2]});
        if (!input.front_facing) n = {-n.x, -n.y, -n.z};
        const float d = dot(n, light) * 0.5f + 0.5f;
        const float f = std::pow(1.0f - std::max(dot(n, v), 0.0f), 2.2f);
        // reflect(-uL, N) = 2*dot(N,uL)*N - uL
        const float nl = dot(n, light);
        const Vec3 refl{2.0f * nl * n.x - light.x, 2.0f * nl * n.y - light.y,
                        2.0f * nl * n.z - light.z};
        const float sp = std::pow(std::max(dot(refl, v), 0.0f), 10.0f);
        const float body = 0.62f + 0.62f * smoothstep(0.3f, 0.95f, d);
        return {input.color[0] * body + 0.10f * f * 0.55f + 0.85f * sp * 0.45f,
                input.color[1] * body + 0.62f * f * 0.55f + 1.0f * sp * 0.45f,
                input.color[2] * body + 0.42f * f * 0.55f + 0.9f * sp * 0.45f};
    }

    if (material.flat) {
        // FLAT branch: unlit.
        return {c[0] * input.color[0], c[1] * input.color[1], c[2] * input.color[2]};
    }

    Vec3 n = normalize({input.normal[0], input.normal[1], input.normal[2]});
    const Vec3 v = normalize({input.view_dir[0], input.view_dir[1], input.view_dir[2]});
    if (!input.front_facing) n = {-n.x, -n.y, -n.z};

    // Cel shadow: hard boundary at d ~ 0.5, shifted by material bias and by
    // vertex alpha (painted AO / shadow gradient), +0.09 overall lift.
    const float d = dot(n, light) * 0.5f + 0.5f;
    const float s = smoothstep(0.49f, 0.51f,
                               d + material.bias * 0.5f - (1.0f - input.color[3]) * 0.9f + 0.09f);
    std::array<float, 3> col;
    for (int i = 0; i < 3; ++i) {
        const float tint = material.shade[i] / std::max(material.base[i], 0.001f);
        col[i] = c[i] * input.color[i] * (tint + (1.0f - tint) * s);
    }

    // Rim: fresnel gated by facing the (flattened, z-flipped) light side.
    const float r = std::pow(1.0f - std::max(dot(n, v), 0.0f), 2.6f);
    const Vec3 rim_dir = normalize({light.x, light.y * 0.4f, -0.15f});
    const float rl = smoothstep(0.42f, 0.50f, r * smoothstep(-0.1f, 0.5f, dot(n, rim_dir)));
    for (int i = 0; i < 3; ++i) col[i] += rl * material.rim * (col[i] * 0.9f + 0.05f);

    // Quality pass (asset_preview.frag mirror; Elegantia quality
    // catalog G13 skin / G16 hair / G26 contact shadow).
    if (input.quality && material.face) {
        // G26 contact shadow under jaw/chin (downward-facing skin).
        const float contact = smoothstep(0.05f, 0.55f, -n.y);
        const float tint[3] = {0.80f, 0.70f, 0.72f};
        for (int i = 0; i < 3; ++i)
            col[i] *= 1.0f + (tint[i] - 1.0f) * contact * 0.55f;
        // G13 warm translucency at grazing angles.
        const float fres = std::pow(1.0f - std::max(dot(n, v), 0.0f), 3.0f);
        const float back = smoothstep(-0.2f, 0.7f,
                                      -(light.x * v.x + light.y * v.y
                                        + light.z * v.z));
        const float warm[3] = {0.45f, 0.12f, 0.10f};
        for (int i = 0; i < 3; ++i)
            col[i] += warm[i] * fres * (0.05f + 0.13f * back);
    }
    if (input.quality && material.hair) {
        // G16 anisotropic-ish sheen along the locks + fresnel sheen.
        const Vec3 h = normalize({light.x + v.x, light.y + v.y,
                                  light.z + v.z});
        const Vec3 tangent = normalize({n.x, 0.001f, n.z});
        const float th = dot(tangent, h);
        const float aniso = std::pow(
            std::sqrt(std::max(1.0f - th * th, 0.0f)), 24.0f);
        const float fres = std::pow(1.0f - std::max(dot(n, v), 0.0f), 3.0f);
        const float gate = smoothstep(-0.1f, 0.4f, dot(n, light));
        const float sheen[3] = {0.92f, 0.88f, 0.98f};
        const float fsheen[3] = {0.80f, 0.74f, 0.90f};
        for (int i = 0; i < 3; ++i)
            col[i] += (sheen[i] * aniso * 0.10f
                       + fsheen[i] * fres * 0.06f) * gate;
    }
    return col;
}

// --- Wireframe overlay (asset_preview.frag) -------------------------------
// Barycentric wireframe, no fillModeNonSolid: the vertex shader emits a
// barycentric coordinate per corner (non-indexed triangles, so
// gl_VertexIndex % 3 picks the corner) and the fragment shader measures
// the distance to the nearest edge in pixels as min(bary / fwidth(bary)).
// These functions mirror that math so tests pin the line width/colour
// compositing. Keep constants in sync with asset_preview.frag.

// Faint face fill in wireframe-only mode: the cel colour mixed toward the
// preview background (the clear colour in preview_gpu.cpp, linear) so the
// shape/shading still reads under the lines without competing with them.
inline constexpr float kPreviewWireFillBackground[3] = {0.72f, 0.80f, 0.86f};
inline constexpr float kPreviewWireFillCelMix = 0.22f;
// Line colour when the material has no line colour of its own (linear,
// near-black blue-grey). preview_gpu.cpp pushes this in place of the
// unset line colour, so the shader always reads material.line.
inline constexpr float kPreviewWireLineFallback[3] = {0.02f, 0.025f, 0.035f};

inline std::array<float, 3> preview_wire_line_color(const PreviewMaterial& material) {
    if (material.has_line)
        return {material.line[0], material.line[1], material.line[2]};
    return {kPreviewWireLineFallback[0], kPreviewWireLineFallback[1],
            kPreviewWireLineFallback[2]};
}

// Line coverage in [0, 1] for a fragment whose barycentric coordinates
// and their screen-space derivatives (fwidth) are given. width_px is the
// full line width in pixels; coverage is 1 within width/2 - 0.5px of an
// edge and fades over a 1px antialiasing band.
inline float preview_wire_line_factor(const float bary[3], const float bary_fwidth[3],
                                      float width_px) {
    using namespace preview_shading_detail;
    float dist_px = 1e30f;
    for (int i = 0; i < 3; ++i)
        dist_px = std::min(dist_px,
                           std::max(bary[i], 0.0f) / std::max(bary_fwidth[i], 1e-6f));
    const float half = std::max(width_px, 0.0f) * 0.5f;
    return 1.0f - smoothstep(half - 0.5f, half + 0.5f, dist_px);
}

// Composite the wireframe over (or instead of) the cel colour.
// Cel: unchanged. CelWireframe: lines over the cel colour. Wireframe:
// faint fill (cel toward background) with lines on top; the caller also
// forces alpha to 1 in this mode so transparent materials still read.
// FormulaWireframe draws no mesh (formula lines only, formula_wireframe.h),
// so it never reaches this composite; it falls back to cel if called.
inline std::array<float, 3> composite_preview_wireframe(
        const std::array<float, 3>& cel, const PreviewMaterial& material,
        PreviewDisplayMode mode, const float bary[3], const float bary_fwidth[3],
        float width_px) {
    if (!preview_wireframe_enabled(mode)) return cel;
    std::array<float, 3> col = cel;
    if (mode == PreviewDisplayMode::Wireframe)
        for (int i = 0; i < 3; ++i)
            col[i] = kPreviewWireFillBackground[i]
                   + (cel[i] - kPreviewWireFillBackground[i]) * kPreviewWireFillCelMix;
    const float factor = preview_wire_line_factor(bary, bary_fwidth, width_px);
    const auto line = preview_wire_line_color(material);
    for (int i = 0; i < 3; ++i) col[i] += (line[i] - col[i]) * factor;
    return col;
}

} // namespace ergo::studio::plugins::asset_import
