#pragma once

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

struct ShadeInput {
    float normal[3] = {0, 0, 1};    // world, need not be unit
    float view_dir[3] = {0, 0, 1};  // surface -> camera, need not be unit
    float color[4] = {1, 1, 1, 1};  // vertex colour, linear; .a shifts shade
    float texel[3] = {1, 1, 1};     // sampled texture, linear; used only
                                    // when material.texture >= 0
    bool front_facing = true;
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
    return col;
}

} // namespace ergo::studio::plugins::asset_import
