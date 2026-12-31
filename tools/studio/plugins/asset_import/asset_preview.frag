#version 450
// Cel shading mirroring the reference viewer (banko.js FS), plus the
// barycentric wireframe display modes (frame.pose2.z: 0 cel, 1 wireframe,
// 2 cel+wireframe; 3 formula wireframe draws no mesh, see
// asset_preview_line.frag; frame.pose2.w: line width in px). Colours are linear throughout; the
// swapchain is expected to be sRGB (hardware encode) and frame.misc.w
// requests a manual encode when it is not. No tone mapping. The wireframe
// math mirrors composite_preview_wireframe() in preview_shading.h; keep
// the constants in sync.
layout(location = 0) in vec3 vNormal;
layout(location = 1) in vec3 vViewDir;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec2 vUv;
layout(location = 4) in vec3 vBary;
layout(location = 0) out vec4 pixel;

layout(set = 0, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 pose0;
    vec4 pose1;
    vec4 pose2;
    vec4 light;
    vec4 camera;
    vec4 misc; // viewport height px, proj[1][1], model height m, sRGB flag
} frame;
layout(set = 0, binding = 1) uniform sampler2D uMap;

layout(push_constant) uniform Material {
    vec4 base;   // rgb linear, a: alpha
    vec4 shade;  // rgb linear
    vec4 line;   // rgb linear, a: line width scale (lw)
    vec4 params; // bias, rim, outline pass flag, has texture flag
    vec4 flags;  // flat, crystal, double sided, transparent
} material;

vec3 encode(vec3 c) {
    if (frame.misc.w < 0.5) return c;
    return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               step(vec3(0.0031308), c));
}

// Line coverage in [0, 1]: distance to the nearest edge in pixels is
// min(bary / fwidth(bary)); full coverage within width/2 - 0.5px of the
// edge, fading over a 1px antialiasing band. Constant px width at any
// zoom or triangle size.
float wire_line_factor(float width_px) {
    vec3 dist_px = max(vBary, vec3(0.0)) / max(fwidth(vBary), vec3(1e-6));
    float nearest = min(dist_px.x, min(dist_px.y, dist_px.z));
    float half_width = max(width_px, 0.0) * 0.5;
    return 1.0 - smoothstep(half_width - 0.5, half_width + 0.5, nearest);
}

void main() {
    if (material.params.z > 0.5) {
        // Outline pass; preview_gpu.cpp only runs it in cel / cel+wire
        // modes (wireframe alone carries its own silhouette lines).
        pixel = vec4(encode(material.line.rgb), 1.0);
        return;
    }
    vec3 base = material.base.rgb;
    if (material.params.w > 0.5) base = texture(uMap, vUv).rgb;

    vec3 N = normalize(vNormal);
    vec3 V = normalize(vViewDir);
    if (!gl_FrontFacing) N = -N;
    vec3 L = normalize(frame.light.xyz);

    vec3 col;
    float alpha = material.base.a;
    if (material.flags.y > 0.5) {
        // CRYSTAL: fresnel + specular over the vertex colour.
        float d = dot(N, L) * 0.5 + 0.5;
        float f = pow(1.0 - max(dot(N, V), 0.0), 2.2);
        float sp = pow(max(dot(reflect(-L, N), V), 0.0), 10.0);
        col = vColor.rgb * (0.62 + 0.62 * smoothstep(0.3, 0.95, d))
            + vec3(0.10, 0.62, 0.42) * f * 0.55
            + vec3(0.85, 1.0, 0.9) * sp * 0.45;
        alpha = 1.0;
    } else if (material.flags.x > 0.5) {
        // FLAT: unlit line / accent materials.
        col = base * vColor.rgb;
    } else {
        // Cel shadow: hard two-tone split. Vertex colour alpha is how
        // easily the shadow takes (1 = takes it fully); bias shifts the
        // boundary.
        float d = dot(N, L) * 0.5 + 0.5;
        float s = smoothstep(0.49, 0.51,
                             d + material.params.x * 0.5 - (1.0 - vColor.a) * 0.9 + 0.09);
        vec3 tint = material.shade.rgb / max(material.base.rgb, vec3(0.001));
        col = base * vColor.rgb * mix(tint, vec3(1.0), s);
        // Rim light from the light side.
        float r = pow(1.0 - max(dot(N, V), 0.0), 2.6);
        float rl = smoothstep(0.42, 0.50,
                              r * smoothstep(-0.1, 0.5,
                                             dot(N, normalize(vec3(L.x, L.y * 0.4, -0.15)))));
        col += rl * material.params.y * (col * 0.9 + 0.05);
    }

    int mode = int(frame.pose2.z + 0.5);
    if (mode == 1 || mode == 2) {
        if (mode == 1) {
            // Wireframe alone: faint face fill (cel colour toward the
            // background clear colour) so the shape still reads, and
            // opaque so transparent materials do not wash the lines out.
            col = mix(vec3(0.72, 0.80, 0.86), col, 0.22);
            alpha = 1.0;
        }
        // material.line is the material's line colour, or the dark
        // fallback preview_gpu.cpp pushes when it has none.
        col = mix(col, material.line.rgb, wire_line_factor(frame.pose2.w));
    }
    pixel = vec4(encode(col), alpha);
}
