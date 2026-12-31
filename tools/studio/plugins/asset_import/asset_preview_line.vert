#version 450
// Formula wireframe (Eigenloft) line segments: position + linear colour in
// normalized model space (formula_wireframe.h), drawn as LINE_LIST by
// preview_gpu.cpp in PreviewDisplayMode::FormulaWireframe. The mesh passes
// are skipped in that mode; this shader applies the same pose deformation
// as asset_preview.vert so the formula lines pose with the camera exactly
// like the mesh would. pose_deform below is a copy of asset_preview.vert's
// (minus outline/barycentric outputs); keep the two in sync, and both with
// pose_deform_cpu in pose_camera.cpp.
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;

layout(location = 0) out vec3 vColor;

layout(set = 0, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 pose0;  // amount, low, high, side
    vec4 pose1;  // front, twist_sign, min_y, max_y
    vec4 pose2;  // time, breath, display mode, wire width px
    vec4 light;  // xyz: light direction (normalized model space)
    vec4 camera; // xyz: camera position (normalized model space)
    vec4 misc;   // viewport height px, proj[1][1], model height m, sRGB flag
} frame;

float band(float h, float centre, float width) {
    float d = (h - centre) / width;
    return exp(-d * d);
}

vec3 pose_deform(vec3 p) {
    float amount = frame.pose0.x;
    float low = frame.pose0.y;
    float high = frame.pose0.z;
    float side = frame.pose0.w;
    float front = frame.pose1.x;
    float min_y = frame.pose1.z;
    float height = max(frame.pose1.w - min_y, 0.0001);
    float h = clamp((p.y - min_y) / height, 0.0, 1.0);

    float hip = band(h, 0.52, 0.10);
    float chest = band(h, 0.72, 0.11);
    float shoulder = band(h, 0.80, 0.07);
    float head = smoothstep(0.82, 0.93, h);
    float twist = amount * side * frame.pose1.y
                * (0.38 * smoothstep(0.45, 0.85, h) + 0.30 * head);

    if (amount > 0.001) {
        float y_scale = 1.0 + amount * (0.16 * low
                                      - 0.10 * high * (1.0 - 0.6 * head)
                                      - 0.025 * front);
        p.y = min_y + (p.y - min_y) * y_scale;
        p.y += amount * low * 0.05 * height * smoothstep(0.25, 0.55, h);
        p.z += amount * height * (low * (0.055 * chest - 0.030 * head + 0.020 * hip)
                                + high * (-0.020 * chest + 0.015 * head));
        p.x += amount * front * height * (0.035 * hip - 0.028 * chest);
        p.x *= 1.0 + amount * front * (0.13 * shoulder + 0.04 * hip);
        float head_scale = 1.0 + amount * high * 0.20 * head;
        p.x *= head_scale;
        p.z *= head_scale;
        p.y += amount * high * 0.02 * height * head;
        float silhouette = 1.0 + amount * side * 0.035 * (chest + hip);
        p.x *= silhouette;
        p.z *= silhouette;
        float c = cos(twist), s = sin(twist);
        p.xz = mat2(c, -s, s, c) * p.xz;
    }

    if (frame.pose2.y > 0.5) {
        float b = sin(frame.pose2.x * 1.7);
        float bs = 1.0 + 0.018 * b * chest;
        p.x *= bs;
        p.z *= bs;
        p.y += 0.003 * height * b * (chest + head);
    }
    return p;
}

void main() {
    vColor = color;
    gl_Position = frame.mvp * vec4(pose_deform(position), 1.0);
}
