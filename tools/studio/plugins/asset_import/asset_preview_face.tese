#version 450
// Tessellation evaluation for the face pass: interpolate the patch, apply
// the same pose deformation as asset_preview.vert (pose_deform below is a
// copy; keep in sync with it and pose_deform_cpu), then displace along the
// normal by the SDF feature height -- eyelid bulge ring, slight iris
// recess, nose-bridge ridge, mouth lift. face_displacement() in
// face_feature.cpp is the CPU mirror with identical formulas. Outputs
// match asset_preview.frag's inputs; vBary is the tessellation coordinate
// (wireframe lines follow the subdivided triangles in this mode).
layout(triangles, equal_spacing, cw) in;

layout(location = 0) in vec3 tePosition[];
layout(location = 1) in vec3 teNormal[];
layout(location = 2) in vec4 teColor[];
layout(location = 3) in vec2 teUv[];
layout(location = 4) in vec3 teOutline[];

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vViewDir;
layout(location = 2) out vec4 vColor;
layout(location = 3) out vec2 vUv;
layout(location = 4) out vec3 vBary;
layout(location = 5) out float vFaceFront;
layout(location = 6) out vec3 vModelPos;

layout(set = 0, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 pose0;  // amount, low, high, side
    vec4 pose1;  // front, twist_sign, min_y, max_y
    vec4 pose2;  // time, breath, display mode, wire width px
    vec4 light;
    vec4 camera; // xyz: camera position (normalized model space)
    vec4 misc;
    vec4 face0;     // mode, yaw deg, fade, iris parallax
    vec4 face1;     // eye width [u<.5, u>.5], eye centre shift [u<.5, u>.5]
    vec4 face2;     // eye alpha [u<.5, u>.5], nose alpha, nose shift
    vec4 face3;     // nose length, mouth width, mouth shift, mouth alpha
    vec4 face_uv0;  // eye offset u, eye centre v, eye half w, eye half h
    vec4 face_uv1;  // iris radius u, nose v, mouth centre v, mouth half w
    vec4 face_uv2;  // mouth depth, displacement scale, 0, 0
    vec4 face_col0;
    vec4 face_col1;
    vec4 face_col2;
    vec4 face_col3;
    vec4 face_col4;
    vec4 glasses0; // rot deg, scale x, shift x, push z (face_feature.h)
    vec4 glasses1; // pivot xyz, enabled flag
    vec4 face_eye; // eye top power, lash scale, lash root alpha, tip drop
    vec4 face_eye2; // eye tilt, wing reach, wing lift, chin sharp
} frame;

layout(push_constant) uniform Material {
    vec4 base;
    vec4 shade;
    vec4 line;
    vec4 params; // bias, rim, outline pass flag, has texture flag
    vec4 flags;  // flat, crystal, skin, transparent
    vec4 face_flags; // x: face, y: glasses, z: hair, w: has line colour
} material;

float band(float h, float centre, float width) {
    float d = (h - centre) / width;
    return exp(-d * d);
}

float pose_twist(float h, float head) {
    return frame.pose0.x * frame.pose0.w * frame.pose1.y
         * (0.38 * smoothstep(0.45, 0.85, h) + 0.30 * head);
}

vec3 pose_deform(vec3 p, out float twist) {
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
    twist = pose_twist(h, head);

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

vec3 rotate_y(vec3 v, float angle) {
    float c = cos(angle), s = sin(angle);
    v.xz = mat2(c, -s, s, c) * v.xz;
    return v;
}

// --- Feature displacement (face_displacement mirror) ----------------------
float sd_ellipse(vec2 p, vec2 r) {
    vec2 a = abs(p);
    float k1 = length(a / r);
    float k2 = length(a / (r * r));
    if (k2 <= 1e-9) return -min(r.x, r.y);
    return k1 * (k1 - 1.0) / k2;
}

// Upturned (tsurime) opening shear, mirrors face_feature.cpp.
float eye_tilt_offset(float qx, float rx, float side) {
    return frame.face_eye2.x * clamp(side * qx / rx, -1.3, 1.3);
}
float sd_eye_opening(vec2 q, vec2 r, float side) {
    float y = q.y + eye_tilt_offset(q.x, r.x, side);
    y *= y < 0.0 ? 1.05 : 0.98;
    float p = frame.face_eye.x;
    if (y >= 0.0 || p == 2.0) return sd_ellipse(vec2(q.x, y), r);
    // Superellipse top half, mirrors face_feature.cpp.
    float a = abs(q.x) / r.x, b = abs(y) / r.y;
    float f = pow(a, p) + pow(b, p) - 1.0;
    float grad = length(vec2(p * pow(a, p - 1.0) / r.x,
                             p * pow(b, p - 1.0) / r.y));
    if (grad <= 1e-9) return -r.y;
    return f / grad;
}

float sd_mouth_arc(vec2 p, float half_w, float depth) {
    float x = clamp(p.x, -half_w, half_w);
    float curve_y = depth * (1.0 - (x / half_w) * (x / half_w));
    float slope = -2.0 * depth * x / (half_w * half_w);
    if (abs(p.x) <= half_w)
        return abs(p.y - curve_y) / sqrt(1.0 + slope * slope);
    return length(p - vec2(x, 0.0));
}

vec4 eye_geom(int i) {
    float side = i == 0 ? -1.0 : 1.0;
    float width = i == 0 ? frame.face1.x : frame.face1.y;
    float shift = i == 0 ? frame.face1.z : frame.face1.w;
    float rx = frame.face_uv0.z * width;
    float cx = 0.5 + side * frame.face_uv0.x + shift;
    return vec4(cx, frame.face_uv0.y, rx, frame.face_uv0.w);
}

float face_displacement(vec2 uv) {
    float fade = frame.face0.z * clamp(vFaceFront, 0.0, 1.0);
    if (fade <= 0.0) return 0.0;
    float h = 0.0;
    for (int i = 0; i < 2; i++) {
        vec4 e = eye_geom(i);
        float eye_alpha = i == 0 ? frame.face2.x : frame.face2.y;
        float side = i == 0 ? -1.0 : 1.0;
        float d_open = sd_eye_opening(uv - e.xy, e.zw, side);
        float ring = exp(-pow(d_open / 0.012, 2.0));
        h += 0.0016 * ring * eye_alpha;
        vec2 ic = vec2(e.x + frame.face0.w, e.y + 0.006);
        float d_iris = sd_ellipse(
            vec2(uv.x - ic.x,
                 uv.y + eye_tilt_offset(uv.x - e.x, e.z, side) - ic.y),
            vec2(frame.face_uv1.x, frame.face_uv1.x * 1.19));
        h -= 0.0007 * (1.0 - smoothstep(-0.004, 0.004, d_iris)) * eye_alpha;
    }
    float du = (uv.x - (0.5 + frame.face2.w * 0.5)) / 0.014;
    float window = smoothstep(frame.face_uv1.y - 0.17, frame.face_uv1.y - 0.06, uv.y)
                 * (1.0 - smoothstep(frame.face_uv1.y - 0.01,
                                     frame.face_uv1.y + 0.03, uv.y));
    h += 0.0024 * exp(-du * du) * window * (0.4 + 0.6 * frame.face2.z);
    float d_mouth = sd_mouth_arc(vec2(uv.x - (0.5 + frame.face3.z),
                                      uv.y - frame.face_uv1.z),
                                 frame.face_uv1.w * frame.face3.y,
                                 frame.face_uv2.x);
    h += 0.0006 * exp(-pow(d_mouth / 0.010, 2.0)) * frame.face3.w;
    return h * fade * frame.face_uv2.y;
}


// Lower-face compaction (face_feature.h face_compact_offset_y): lift
// face-material vertices below the eye line so the jaw/chin reads
// shorter (long-face correction). Peaks at the chin (eye_y - 0.057),
// fades into the neck; frame.face_uv2.zw = amount / eye-line height,
// scaled by the feature fade. Identity when amount is 0.
float face_compact_offset_y(float y) {
    float amount = frame.face_uv2.z;
    float eye_y = frame.face_uv2.w;
    if (amount <= 0.0 || frame.face0.z <= 0.0) return 0.0;
    float t = (eye_y - y) / 0.057;
    if (t <= 0.0) return 0.0;
    float window = smoothstep(0.0, 0.25, t)
                 * (1.0 - smoothstep(1.0, 1.45, t));
    return amount * (eye_y - y) * window * frame.face0.z;
}

// Front chin sharpening (face_feature.h face_chin_sharp_transform):
// while the camera is near the front, jaw vertices below the mouth
// pull toward the centre line and the chin tip drops a touch, so
// the round modelled chin reads sharp from the front. Fades out by
// |yaw| 50; amount in frame.face_eye2.w (0 = off).
vec3 face_chin_sharp(vec3 p) {
    float amount = frame.face_eye2.w;
    if (amount <= 0.0 || frame.face0.z <= 0.0) return p;
    float front = 1.0 - smoothstep(20.0, 50.0, abs(frame.face0.y));
    if (front <= 0.0) return p;
    float eye_y = frame.face_uv2.w;
    float t = (eye_y - p.y) / 0.057;
    if (t <= 0.30) return p;
    float window = smoothstep(0.35, 0.80, t)
                 * (1.0 - 0.30 * smoothstep(0.95, 1.10, t));
    float side = smoothstep(0.004, 0.020, abs(p.x));
    float frontness = smoothstep(-0.010, 0.030, p.z);
    p.x *= 1.0 - amount * window * front * side
                      * (0.35 + 0.65 * frontness);
    float tip = (1.0 - smoothstep(0.0, 0.012, abs(p.x)))
              * smoothstep(0.88, 1.0, t) * frontness;
    p.y -= amount * 0.013 * tip * front;
    return p;
}

void main() {
    vec3 w = gl_TessCoord;
    vec3 position = tePosition[0] * w.x + tePosition[1] * w.y + tePosition[2] * w.z;
    vec3 normal = normalize(teNormal[0] * w.x + teNormal[1] * w.y + teNormal[2] * w.z);
    vColor = teColor[0] * w.x + teColor[1] * w.y + teColor[2] * w.z;
    vUv = teUv[0] * w.x + teUv[1] * w.y + teUv[2] * w.z;
    vBary = w;
    vFaceFront = smoothstep(-0.005, 0.02, position.z);
    vModelPos = position;

    if (material.face_flags.x > 0.5 && frame.face0.x > 0.5) {
        position.y += face_compact_offset_y(position.y);
        position = face_chin_sharp(position);
    }
    float twist;
    vec3 p = pose_deform(position, twist);
    vNormal = normalize(rotate_y(normal, twist));
    // Displace along the (twisted) normal; magnitude is in normalized
    // model units, like the outline width in asset_preview.vert.
    if (material.face_flags.x > 0.5 && frame.face0.x > 1.5)
        p += vNormal * face_displacement(vUv);
    vViewDir = frame.camera.xyz - p;
    gl_Position = frame.mvp * vec4(p, 1.0);
}
