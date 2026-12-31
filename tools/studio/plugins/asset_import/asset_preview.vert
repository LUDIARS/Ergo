#version 450
// Visus model preview with camera-linked pose deformation.
//
// Vertices arrive in normalized model space (XZ centred, feet y=0, head
// y=1; see preview_mesh.cpp) with a flat lit colour. The CPU side of the
// contract is pose_camera.h: it owns the camera (azimuth / elevation / FOV),
// turns the camera direction into pose weights, smooths them, and passes
// everything through push constants. pose_deform() below mirrors
// pose_deform_cpu() exactly; keep the two in sync.
//
// The colour attribute is passed through untouched, so material colour and
// the CPU flat lighting are unaffected by the deformation.
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 litColor;

layout(push_constant) uniform PoseFrame {
    mat4 mvp;
    vec4 pose0; // amount, low, high, side
    vec4 pose1; // front, twist_sign, min_y, max_y
    vec4 pose2; // time_seconds, breath, 0, 0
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
    float twist_sign = frame.pose1.y;
    float min_y = frame.pose1.z;
    float height = max(frame.pose1.w - min_y, 0.0001);
    float h = clamp((p.y - min_y) / height, 0.0, 1.0);

    float hip = band(h, 0.52, 0.10);
    float chest = band(h, 0.72, 0.11);
    float shoulder = band(h, 0.80, 0.07);
    float head = smoothstep(0.82, 0.93, h);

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
        float twist = amount * side * twist_sign
                    * (0.38 * smoothstep(0.45, 0.85, h) + 0.30 * head);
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

void main() {
    gl_Position = frame.mvp * vec4(pose_deform(position), 1.0);
    litColor = color;
}
