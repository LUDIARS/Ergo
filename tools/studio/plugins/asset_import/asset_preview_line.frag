#version 450
// Formula wireframe lines: flat linear colour (the part's line/base
// colour, baked per vertex by formula_wireframe.cpp), sRGB-encoded the
// same way as asset_preview.frag when the swapchain does not do it
// (frame.misc.w). Opaque; depth testing in the line pipeline hides the
// far side, so the shape reads as a hidden-line drawing.
layout(location = 0) in vec3 vColor;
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

vec3 encode(vec3 c) {
    if (frame.misc.w < 0.5) return c;
    return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               step(vec3(0.0031308), c));
}

void main() {
    pixel = vec4(encode(vColor), 1.0);
}
