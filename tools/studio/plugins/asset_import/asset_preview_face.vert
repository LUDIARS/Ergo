#version 450
// Vertex stage for the tessellated face pass (FaceFeatureMode::Tessellated,
// face_feature.h). Pass-through only: pose deformation and feature
// displacement happen per generated vertex in asset_preview_face.tese, so
// subdivided vertices deform exactly like the base mesh would. Used only
// for face-material draws; every other draw keeps asset_preview.vert, and
// when tessellation is unavailable preview_gpu.cpp falls back to that
// pipeline with the fragment SDF face unchanged.
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec4 color;
layout(location = 3) in vec2 uv;
layout(location = 4) in vec3 outlineNormal;

layout(location = 0) out vec3 tcPosition;
layout(location = 1) out vec3 tcNormal;
layout(location = 2) out vec4 tcColor;
layout(location = 3) out vec2 tcUv;
layout(location = 4) out vec3 tcOutline;

void main() {
    tcPosition = position;
    tcNormal = normal;
    tcColor = color;
    tcUv = uv;
    tcOutline = outlineNormal;
    gl_Position = vec4(position, 1.0);
}
