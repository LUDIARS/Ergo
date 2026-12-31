#pragma once

#include "pose_camera.h"
#include "preview_scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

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
// (The procedural skin albedo is the one exception: in the shader it
// modulates the base *before* face_feature_shade, so the drawn eyes
// and lips stay clean; here it modulates whatever texel arrives.)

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
    // The skin SSS + procedural skin texture below ride the same
    // gate (no separate toggle: they are part of the quality look,
    // and the painted default must stay bit-identical).
    bool quality = false;
    // Normalized model-space position (feet y=0, head top y=1) and
    // its per-pixel footprint in the same units. The procedural skin
    // texture is evaluated in model space because the plain skin
    // material has no UVs (Banko v5 neck/hands/legs); the footprint
    // fades the fine grain/pore octaves out before they alias at
    // full-body distance. Default footprint is a face close-up.
    float model_pos[3] = {0, 0.9f, 0};
    float footprint = 0.0002f;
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

// --- Skin SSS + procedural skin texture -----------------------------------
// Fake subsurface scattering and a procedural skin texture for skin
// materials (PreviewMaterial::skin), part of the quality pass (only
// while the SDF face is on). Mirrored in asset_preview.frag and in the
// capture Python (glasses_shots.py apply_quality); keep the formulas
// and constants in sync across the three.
//
// SSS approximation (anime-strength, composited over the cel term so
// the two-tone split survives):
//  - Terminator reddening: a warm scatter band centred where
//    dot(N,L) crosses ~0, i.e. just inside the cel shadow edge --
//    light that entered the lit side and exits in the shade. The
//    wrap-diffuse width (0.34 in dot(N,L)) is what softens the
//    boundary read without moving the cel split itself.
//  - Transmission: Barré-Brisebois-style light-through-thin-parts,
//    pow(saturate(dot(V, -(L + N*distortion))), power) scaled by a
//    thickness approximation (thin at grazing angles / silhouette
//    and on downward-facing skin such as the jaw underside; no
//    thickness map exists in the preview, so this is the proxy).
//    Strongest backlit, which is when ears/jaw edge glow.
//  - The Elegantia G13 grazing warm translucency already in the
//    quality pass stays; SSS adds the terminator band, the
//    transmission lobe and a soft skin specular (below).
//
// Procedural texture (no image asset; 3D value-noise fbm in
// normalized model space, triplanar by construction so the UV-less
// skin material works and there are no seams):
//  - blood: low-frequency fbm (scale 48, ~33mm features on Banko)
//    driving a pink/red albedo variation (blood-flow blotching),
//  - mottle: mid fbm (scale 150, ~10mm) colour unevenness, also
//    modulating the specular (roughness variation),
//  - grain: fine fbm (scale 520, ~3mm) micro albedo + bump
//    (normal perturbation from the height gradient),
//  - pores: sparse thresholded noise cells (scale 950, ~1.7mm)
//    darkening + denting.
// Fine octaves fade by pixel footprint so they read in a face
// close-up and disappear (instead of aliasing) at full-body range.
// Amplitudes are a few percent: visible texture up close, never
// dirty. The albedo modulation is applied under the SDF face
// features (the shader modulates the base before face_feature_shade
// draws eyes/lips over it), so features stay clean.

struct SkinProcedural {
    float albedo[3];     // multiplier on the base colour
    float bump_grad[3];  // height gradient wrt model pos (for normal perturb)
    float roughness;     // 0..1-ish, modulates the skin specular
};

namespace preview_shading_detail {

// Integer lattice hash -> [0,1). Identical in GLSL (uint arithmetic)
// and in the capture Python (numpy uint32 overflow).
inline float skin_hash(int ix, int iy, int iz) {
    std::uint32_t h = static_cast<std::uint32_t>(ix) * 0x8da6b343u
                    ^ static_cast<std::uint32_t>(iy) * 0xd8163841u
                    ^ static_cast<std::uint32_t>(iz) * 0xcb1ab31fu;
    h ^= h >> 13;
    h *= 0x165667b1u;
    h ^= h >> 16;
    return static_cast<float>(h) * (1.0f / 4294967296.0f);
}

inline float skin_noise(float x, float y, float z) {
    const int ix = static_cast<int>(std::floor(x));
    const int iy = static_cast<int>(std::floor(y));
    const int iz = static_cast<int>(std::floor(z));
    const float fx = x - static_cast<float>(ix);
    const float fy = y - static_cast<float>(iy);
    const float fz = z - static_cast<float>(iz);
    const float ux = fx * fx * (3.0f - 2.0f * fx);
    const float uy = fy * fy * (3.0f - 2.0f * fy);
    const float uz = fz * fz * (3.0f - 2.0f * fz);
    auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
    const float c000 = skin_hash(ix, iy, iz);
    const float c100 = skin_hash(ix + 1, iy, iz);
    const float c010 = skin_hash(ix, iy + 1, iz);
    const float c110 = skin_hash(ix + 1, iy + 1, iz);
    const float c001 = skin_hash(ix, iy, iz + 1);
    const float c101 = skin_hash(ix + 1, iy, iz + 1);
    const float c011 = skin_hash(ix, iy + 1, iz + 1);
    const float c111 = skin_hash(ix + 1, iy + 1, iz + 1);
    return lerp(lerp(lerp(c000, c100, ux), lerp(c010, c110, ux), uy),
                lerp(lerp(c001, c101, ux), lerp(c011, c111, ux), uy), uz);
}

// 3-octave fbm, mean ~0.5.
inline float skin_fbm(float x, float y, float z) {
    float sum = 0.5f * skin_noise(x, y, z);
    sum += 0.25f * skin_noise(x * 2.03f + 5.2f, y * 2.03f + 1.3f,
                              z * 2.03f + 2.8f);
    sum += 0.125f * skin_noise(x * 4.11f + 9.1f, y * 4.11f + 3.7f,
                               z * 4.11f + 6.4f);
    return sum / 0.875f;
}

// Fine-octave fade: 1 in a close-up, 0 once a pixel covers several
// noise cells.
inline float skin_fade(float scale, float footprint) {
    return clamp01(0.35f / std::max(scale * footprint, 1e-6f));
}

inline float skin_height(const float p[3], float fade_grain, float fade_pore) {
    const float grain = skin_fbm(p[0] * 520.0f + 27.3f, p[1] * 520.0f + 8.9f,
                                 p[2] * 520.0f + 15.1f);
    const float pore_n = skin_noise(p[0] * 950.0f + 41.1f,
                                    p[1] * 950.0f + 23.7f,
                                    p[2] * 950.0f + 31.9f);
    const float pore = smoothstep(0.80f, 0.95f, pore_n);
    return (grain - 0.5f) * fade_grain - pore * 0.35f * fade_pore;
}

} // namespace preview_shading_detail

inline SkinProcedural skin_procedural(const float pos[3], float footprint) {
    using namespace preview_shading_detail;
    const float blood = skin_fbm(pos[0] * 48.0f + 3.1f, pos[1] * 48.0f + 7.7f,
                                 pos[2] * 48.0f + 1.9f);
    const float mottle = skin_fbm(pos[0] * 150.0f + 13.7f,
                                  pos[1] * 150.0f + 4.3f,
                                  pos[2] * 150.0f + 9.8f);
    const float fade_grain = skin_fade(520.0f, footprint);
    const float fade_pore = skin_fade(950.0f, footprint);
    const float grain = skin_fbm(pos[0] * 520.0f + 27.3f,
                                 pos[1] * 520.0f + 8.9f,
                                 pos[2] * 520.0f + 15.1f);
    const float pore_n = skin_noise(pos[0] * 950.0f + 41.1f,
                                    pos[1] * 950.0f + 23.7f,
                                    pos[2] * 950.0f + 31.9f);
    const float pore = smoothstep(0.80f, 0.95f, pore_n) * fade_pore;

    SkinProcedural out;
    const float b = blood - 0.5f;
    const float m = mottle - 0.5f;
    const float g = (grain - 0.5f) * fade_grain;
    out.albedo[0] = 1.0f + b * 0.080f + m * 0.040f + g * 0.028f - pore * 0.040f;
    out.albedo[1] = 1.0f + b * 0.026f + m * 0.030f + g * 0.028f - pore * 0.028f;
    out.albedo[2] = 1.0f + b * 0.032f + m * 0.027f + g * 0.028f - pore * 0.024f;
    out.roughness = clamp01(0.35f + 0.65f * mottle);
    // Bump gradient by central differences on the height field.
    const float eps = 1.0f / 520.0f;
    for (int i = 0; i < 3; ++i) {
        float pp[3] = {pos[0], pos[1], pos[2]};
        float pm[3] = {pos[0], pos[1], pos[2]};
        pp[i] += eps;
        pm[i] -= eps;
        out.bump_grad[i] = (skin_height(pp, fade_grain, fade_pore)
                            - skin_height(pm, fade_grain, fade_pore))
                         / (2.0f * eps);
    }
    return out;
}

// Additive SSS + skin specular term (linear RGB), composited over
// the cel colour. base is the (procedurally modulated) base colour
// so the scatter tint follows the skin tone. n/v/l are unit,
// l toward the light. roughness from skin_procedural.
inline std::array<float, 3> skin_sss_term(const std::array<float, 3>& base,
                                          const float n[3], const float v[3],
                                          const float l[3], float roughness) {
    using namespace preview_shading_detail;
    const Vec3 nn{n[0], n[1], n[2]};
    const Vec3 vv{v[0], v[1], v[2]};
    const Vec3 ll{l[0], l[1], l[2]};
    const float ndl = dot(nn, ll);
    const float ndv = std::max(dot(nn, vv), 0.0f);
    // Scatter colour: deep warm red, scaled by the skin tone so a
    // darker skin material scatters proportionally less.
    float scatter[3];
    const float deep[3] = {0.55f, 0.16f, 0.12f};
    for (int i = 0; i < 3; ++i)
        scatter[i] = deep[i] * (0.35f + 0.65f * clamp01(base[i]));
    // Terminator band (wrap width 0.34 in dot(N,L)).
    const float band_x = (ndl + 0.02f) / 0.34f;
    const float band = std::exp(-band_x * band_x);
    // Transmission through thin parts (thickness proxy: grazing +
    // downward-facing).
    const Vec3 lt = normalize({ll.x + nn.x * 0.4f, ll.y + nn.y * 0.4f,
                               ll.z + nn.z * 0.4f});
    const float trans_dot = clamp01(-dot(vv, lt));
    const float thickness = std::min(
        0.30f + 0.70f * std::pow(1.0f - ndv, 2.0f)
            + 0.25f * smoothstep(0.05f, 0.55f, -nn.y),
        1.15f);
    const float trans = std::pow(trans_dot, 3.0f) * thickness;
    // Soft skin specular, roughness-modulated (oily patches shine).
    const Vec3 h = normalize({ll.x + vv.x, ll.y + vv.y, ll.z + vv.z});
    const float spec = std::pow(std::max(dot(nn, h), 0.0f), 42.0f)
                     * 0.06f * (1.15f - 0.75f * roughness)
                     * smoothstep(-0.05f, 0.25f, ndl);
    std::array<float, 3> add;
    const float spec_col[3] = {1.0f, 0.92f, 0.88f};
    for (int i = 0; i < 3; ++i)
        add[i] = scatter[i] * (band * 0.16f + trans * 0.38f)
               + spec_col[i] * spec;
    return add;
}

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

    // Skin SSS + procedural texture (quality pass only). The albedo
    // modulation goes under the cel term (and, in the shader, under
    // the SDF face features); the bump gradient perturbs the normal
    // the cel boundary / rim / SSS see, capped so the silhouette
    // shading never breaks up.
    const bool skin_quality = input.quality && (material.face || material.skin);
    float base_mod[3] = {c[0], c[1], c[2]};
    float skin_roughness = 0.6f;
    if (skin_quality) {
        const SkinProcedural proc =
            skin_procedural(input.model_pos, input.footprint);
        for (int i = 0; i < 3; ++i) base_mod[i] = c[i] * proc.albedo[i];
        skin_roughness = proc.roughness;
        Vec3 grad{proc.bump_grad[0], proc.bump_grad[1], proc.bump_grad[2]};
        const float gn = dot(grad, n);
        grad = {grad.x - n.x * gn, grad.y - n.y * gn, grad.z - n.z * gn};
        Vec3 perturb{grad.x * 0.0012f, grad.y * 0.0012f, grad.z * 0.0012f};
        const float plen = std::sqrt(dot(perturb, perturb));
        if (plen > 0.08f) {
            const float k = 0.08f / plen;
            perturb = {perturb.x * k, perturb.y * k, perturb.z * k};
        }
        n = normalize({n.x + perturb.x, n.y + perturb.y, n.z + perturb.z});
    }

    // Cel shadow: hard boundary at d ~ 0.5, shifted by material bias and by
    // vertex alpha (painted AO / shadow gradient), +0.09 overall lift.
    const float d = dot(n, light) * 0.5f + 0.5f;
    const float s = smoothstep(0.49f, 0.51f,
                               d + material.bias * 0.5f - (1.0f - input.color[3]) * 0.9f + 0.09f);
    std::array<float, 3> col;
    for (int i = 0; i < 3; ++i) {
        const float tint = material.shade[i] / std::max(material.base[i], 0.001f);
        col[i] = base_mod[i] * input.color[i] * (tint + (1.0f - tint) * s);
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
    if (skin_quality) {
        // SSS terminator band + transmission + skin specular,
        // composited over the cel colour (skin_sss_term above).
        const std::array<float, 3> base_arr = {base_mod[0], base_mod[1],
                                               base_mod[2]};
        const float na[3] = {n.x, n.y, n.z};
        const float va[3] = {v.x, v.y, v.z};
        const float la[3] = {light.x, light.y, light.z};
        const auto add = skin_sss_term(base_arr, na, va, la, skin_roughness);
        // Skin-colour mask: the SDF eyes/lips drawn into the base
        // must not scatter, so fade SSS out where the base colour
        // leaves the material skin tone (iris/lash/sclera/lips).
        float dist2 = 0.0f;
        for (int i = 0; i < 3; ++i) {
            const float dd = base_mod[i] - material.base[i];
            dist2 += dd * dd;
        }
        const float mask = 1.0f - smoothstep(0.08f, 0.30f, std::sqrt(dist2));
        for (int i = 0; i < 3; ++i) col[i] += add[i] * mask;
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
