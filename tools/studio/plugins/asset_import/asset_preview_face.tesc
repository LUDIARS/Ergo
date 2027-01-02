#version 450
// Tessellation control for the face pass: subdivide only patches whose UV
// footprint intersects the feature band (eyes/nose/mouth), at a level from
// the patch UV span -- face_tess_level() in face_feature.cpp, same formula.
// Edge levels depend only on the shared edge's UVs, so neighbouring patches
// agree and the displaced surface stays crack-free; patches outside the
// band stay at level 1 (identical to the non-tessellated draw).
layout(vertices = 3) out;

layout(location = 0) in vec3 tcPosition[];
layout(location = 1) in vec3 tcNormal[];
layout(location = 2) in vec4 tcColor[];
layout(location = 3) in vec2 tcUv[];
layout(location = 4) in vec3 tcOutline[];

layout(location = 0) out vec3 tePosition[];
layout(location = 1) out vec3 teNormal[];
layout(location = 2) out vec4 teColor[];
layout(location = 3) out vec2 teUv[];
layout(location = 4) out vec3 teOutline[];

layout(set = 0, binding = 0) uniform Frame {
    mat4 mvp;
    vec4 pose0;
    vec4 pose1;
    vec4 pose2;
    vec4 light;
    vec4 camera;
    vec4 misc;
    vec4 face0;     // mode, yaw deg, fade, iris parallax
    vec4 face1;     // eye width/shift
    vec4 face2;     // eye alpha, nose alpha/shift
    vec4 face3;     // nose length, mouth width/shift/alpha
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
} frame;

// face_tess_level() mirror: 1 outside the feature band, else level from
// the UV span so displacement detail is roughly uniform.
float tess_level(vec2 uv_min, vec2 uv_max) {
    float band_u0 = 0.5 - frame.face_uv0.x - frame.face_uv0.z * 1.5;
    float band_u1 = 0.5 + frame.face_uv0.x + frame.face_uv0.z * 1.5;
    float band_v0 = frame.face_uv0.y - frame.face_uv0.w * 1.8;
    float band_v1 = frame.face_uv1.z + 0.06;
    if (uv_max.x < band_u0 || uv_min.x > band_u1
        || uv_max.y < band_v0 || uv_min.y > band_v1)
        return 1.0;
    float span = max(uv_max.x - uv_min.x, uv_max.y - uv_min.y);
    return clamp(span / 0.004, 2.0, 12.0);
}

void main() {
    tePosition[gl_InvocationID] = tcPosition[gl_InvocationID];
    teNormal[gl_InvocationID] = tcNormal[gl_InvocationID];
    teColor[gl_InvocationID] = tcColor[gl_InvocationID];
    teUv[gl_InvocationID] = tcUv[gl_InvocationID];
    teOutline[gl_InvocationID] = tcOutline[gl_InvocationID];
    if (gl_InvocationID == 0) {
        // Outer level i belongs to the edge opposite vertex i.
        for (int i = 0; i < 3; i++) {
            vec2 a = tcUv[(i + 1) % 3];
            vec2 b = tcUv[(i + 2) % 3];
            gl_TessLevelOuter[i] = tess_level(min(a, b), max(a, b));
        }
        vec2 uv_min = min(tcUv[0], min(tcUv[1], tcUv[2]));
        vec2 uv_max = max(tcUv[0], max(tcUv[1], tcUv[2]));
        gl_TessLevelInner[0] = tess_level(uv_min, uv_max);
    }
}
