#version 450
// Visus model preview: camera-linked pose deformation + cel shading inputs.
//
// This mirrors the reference viewer shading (banko.js in the Banko/Suihime
// model package): vertices arrive in normalized model space (XZ centred,
// feet y=0, head y=1) with normal, vertex colour (alpha = how easily the
// cel shadow takes), UV and the _OUTLINE normal. The pose deformation from
// the pose camera is applied first (pose_deform mirrors pose_deform_cpu in
// pose_camera.cpp; keep the two in sync), then the fragment shader does the
// cel shadow / rim / crystal shading. The outline pass reuses this shader
// with material.flags.x set: it pushes vertices along the outline normal by
// a constant screen-space width and is drawn with front-face culling.
// Display modes (frame.pose2.z, PreviewDisplayMode in pose_camera.h):
// 0 cel, 1 wireframe, 2 cel+wireframe, 3 formula wireframe. The formula
// mode draws no mesh -- preview_gpu.cpp skips these passes and draws the
// Eigenloft line segments with asset_preview_line.vert instead (same pose
// deformation). Barycentric wireframe lines are drawn in the fragment
// shader from vBary + fwidth, so no fillModeNonSolid is needed and the
// pose deformation above applies unchanged in every mesh mode.
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec4 color;
layout(location = 3) in vec2 uv;
layout(location = 4) in vec3 outlineNormal;

layout(location = 0) out vec3 vNormal;
layout(location = 1) out vec3 vViewDir;
layout(location = 2) out vec4 vColor;
layout(location = 3) out vec2 vUv;
layout(location = 4) out vec3 vBary;
layout(location = 5) out float vFaceFront;
layout(location = 6) out vec3 vModelPos; // normalized model space (skin SSS/procedural)

layout(set = 0, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 pose0;  // amount, low, high, side
    vec4 pose1;  // front, twist_sign, min_y, max_y
    vec4 pose2;  // time, breath, display mode, wire width px
    vec4 light;  // xyz: light direction (normalized model space)
    vec4 camera; // xyz: camera position (normalized model space)
    vec4 misc;   // viewport height px, proj[1][1], model height m, sRGB flag
    // Face-feature block (face_feature.h); declared in full so the block
    // matches the fragment shader's, unused in this stage.
    vec4 face0;
    vec4 face1;
    vec4 face2;
    vec4 face3;
    vec4 face_uv0;
    vec4 face_uv1;
    vec4 face_uv2;
    vec4 face_col0;
    vec4 face_col1;
    vec4 face_col2;
    vec4 face_col3;
    vec4 face_col4;
    vec4 glasses0; // rot deg, scale x, shift x, push z (face_feature.h)
    vec4 glasses1; // pivot xyz, enabled flag
    vec4 face_eye;  // eye top power, lash scale, root alpha, tip drop
    vec4 face_eye2; // eye tilt, wing reach, wing lift, chin sharp
} frame;

layout(push_constant) uniform Material {
    vec4 base;   // rgb linear, a: alpha
    vec4 shade;  // rgb linear
    vec4 line;   // rgb linear, a: line width scale (lw)
    vec4 params; // bias, rim, outline pass flag, has texture flag
    vec4 flags;  // flat, crystal, skin, transparent
    vec4 face_flags; // x: face, y: glasses, z: hair, w: has line colour
} material;

float band(float h, float centre, float width) {
    float d = (h - centre) / width;
    return exp(-d * d);
}

// Twist angle at a given normalized height; shared by position and normal.
float pose_twist(float h, float head) {
    float amount = frame.pose0.x;
    float side = frame.pose0.w;
    float twist_sign = frame.pose1.y;
    return amount * side * twist_sign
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
        // Vertical: low angle stretches, high angle compresses (head less),
        // front slightly compresses to drop the centre of gravity.
        float y_scale = 1.0 + amount * (0.16 * low
                                      - 0.10 * high * (1.0 - 0.6 * head)
                                      - 0.025 * front);
        p.y = min_y + (p.y - min_y) * y_scale;
        // Low angle: lift everything above the knees so legs read longer.
        p.y += amount * low * 0.05 * height * smoothstep(0.25, 0.55, h);
        // Arch: chest opens and head pulls back when shot from below,
        // slight forward lean when shot from above.
        p.z += amount * height * (low * (0.055 * chest - 0.030 * head + 0.020 * hip)
                                + high * (-0.020 * chest + 0.015 * head));
        // Front: contrapposto weight shift (hip and chest oppose) and
        // shoulder emphasis.
        p.x += amount * front * height * (0.035 * hip - 0.028 * chest);
        p.x *= 1.0 + amount * front * (0.13 * shoulder + 0.04 * hip);
        // High angle: head emphasis.
        float head_scale = 1.0 + amount * high * 0.20 * head;
        p.x *= head_scale;
        p.z *= head_scale;
        p.y += amount * high * 0.02 * height * head;
        // Diagonal/side: silhouette swell, then twist the upper body toward
        // the camera and turn the head further still.
        float silhouette = 1.0 + amount * side * 0.035 * (chest + hip);
        p.x *= silhouette;
        p.z *= silhouette;
        float c = cos(twist), s = sin(twist);
        p.xz = mat2(c, -s, s, c) * p.xz;
    }

    // Breathing: a barely-there swell around the chest.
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

// Glasses cheat (face_feature.h glasses_transform): scale x about the
// pivot, rotate around the vertical axis through the pivot toward the
// camera, translate. Applied in model space before the pose deformation
// so the head twist carries the glasses with the head. Identity at
// yaw 0; frame.glasses1.w is 0 unless the SDF face is on.
vec3 glasses_deform(vec3 p) {
    float rad = radians(frame.glasses0.x);
    float c = cos(rad), s = sin(rad);
    vec3 pivot = frame.glasses1.xyz;
    float x = (p.x - pivot.x) * frame.glasses0.y;
    float z = p.z - pivot.z;
    p.x = pivot.x + x * c + z * s + frame.glasses0.z;
    p.y += frame.face_col2.w;  // frame follows the preset eye line
    p.z = pivot.z - x * s + z * c + frame.glasses0.w;
    return p;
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
    float twist;
    vec3 pos = position;
    vec3 nrm = normal;
    vec3 oln = outlineNormal;
    if (material.face_flags.y > 0.5 && frame.glasses1.w > 0.5) {
        pos = glasses_deform(pos);
        float rad = radians(frame.glasses0.x);
        nrm = rotate_y(nrm, rad);
        oln = rotate_y(oln, rad);
    }
    if (material.face_flags.x > 0.5 && frame.face0.x > 0.5) {
        pos.y += face_compact_offset_y(pos.y);
        pos = face_chin_sharp(pos);
    }
    vec3 p = pose_deform(pos, twist);
    vNormal = normalize(rotate_y(nrm, twist));
    vColor = color;
    vUv = uv;
    // Barycentric corner for the wireframe modes. Draws are non-indexed
    // triangle lists whose first vertex is a multiple of 3, so
    // gl_VertexIndex % 3 is the corner within the triangle.
    vBary = vec3(0.0);
    vBary[gl_VertexIndex % 3] = 1.0;
    // Face-front factor for the SDF face (face_feature.h): model-space z
    // before deformation, front is +Z in normalized space. Back-of-head
    // and ear vertices share the face UVs and must not draw features.
    vFaceFront = smoothstep(-0.005, 0.02, position.z);
    vModelPos = position;

    if (material.params.z > 0.5) {
        // Outline pass (banko.js OV): constant screen-space width, capped
        // at a real-world size so distant shots thin out. uW in the
        // reference is 1.75px at a 900px-tall viewport, scaled by lw; the
        // cap is 0.0022m * lw. Positions here are normalized by model
        // height, so both terms divide by it.
        vec4 clip = frame.mvp * vec4(p, 1.0);
        float px = clip.w * 2.0 / (frame.misc.y * frame.misc.x); // model units per px (normalized)
        float k = max(1.0, frame.misc.x / 900.0);
        float w = min(1.75 * k * material.line.a * px,
                      0.0022 * material.line.a / frame.misc.z);
        vec3 n = normalize(rotate_y(oln, twist));
        p += n * w;
        // Reference pushes the outline slightly away from the camera.
        p -= normalize(frame.camera.xyz - p) * w * 0.12;
    }

    vViewDir = frame.camera.xyz - p;
    gl_Position = frame.mvp * vec4(p, 1.0);
}
