#pragma once

#include "face_feature.h"

#include <cstdint>
#include <vector>

namespace ergo::studio::plugins::asset_import {

// CPU-side scene for the asset-import preview, loaded straight from a GLB by
// glb_preview.h. Pictor's static import drops UVs, vertex colours, the
// _OUTLINE attribute, material extras, textures and skinning, so the cel
// look of the reference viewer (banko.js: cel shade, texture, outline,
// crystal) cannot be rebuilt from it; this is the data that can.
//
// No Pictor/GLFW dependency: the loader and the shading mirror
// (preview_shading.h) build and test anywhere, and the GPU side uploads
// these arrays as they are.
//
// Colour space: material base/shade/line and vertex colours are linear.
// Texture pixels stay sRGB bytes; the GPU side is expected to sample them
// through an sRGB view (or convert in the shader), matching banko.js where
// the map is sRGB and everything else is linear working space.

struct PreviewVertex {
    float position[3] = {};  // normalized model space (see PreviewScene)
    float normal[3] = {};    // unit, world orientation
    float color[4] = {1, 1, 1, 1};  // COLOR_0, linear; alpha drives cel shade
    float uv[2] = {};
    float outline[3] = {};   // unit; _OUTLINE direction, or the normal
};

struct PreviewMaterial {
    float base[3] = {1, 1, 1};   // linear
    float shade[3] = {1, 1, 1};  // linear; == base when the model has none
    float line[3] = {0, 0, 0};   // linear; valid only when has_line
    float bias = 0;              // cel-shadow boundary shift (extras.bias)
    float rim = 0;               // rim strength (extras.rim)
    float alpha = 1;
    float line_width = 1;        // extras.lw, relative outline width
    bool has_line = false;
    bool flat = false;           // unlit (extras.flat)
    bool crystal = false;        // fresnel crystal (extras.crystal)
    bool double_sided = false;
    bool transparent = false;    // alpha < 1 or alphaMode BLEND
    int texture = -1;            // PreviewScene::textures index, -1 = none
    bool face = false;           // face material (name/extras.tex == "face"):
                                 // procedural SDF features apply (face_feature.h)
    bool glasses = false;        // glasses frame/lens material (name
                                 // "glasses"/"lens"): the yaw cheat in
                                 // face_feature.h moves these vertices
    bool hair = false;           // hair material (name/extras.tex ==
                                 // "hair", not "hairin" which has no
                                 // UVs): strand groove shading
                                 // (face_feature.h hair_strand)
    bool skin = false;           // skin material (the face material, or
                                 // name/extras.tex == "skin"): SSS +
                                 // procedural skin texture in the
                                 // quality pass (preview_shading.h).
                                 // Material-common, not preset-bound:
                                 // Banko and Suihime both get it while
                                 // the SDF face is on.
};

struct PreviewTexture {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba;  // sRGB bytes, row-major, top row first
};

struct PreviewDraw {
    uint32_t first = 0;  // first vertex in PreviewScene::vertices
    uint32_t count = 0;  // vertex count, multiple of 3, non-indexed
    int material = 0;    // PreviewScene::materials index
};

struct PreviewScene {
    // Non-indexed triangles, normalized: XZ centred on the origin, feet at
    // y=0, head top at y=1 (the space pose_camera.h deforms in).
    std::vector<PreviewVertex> vertices;
    std::vector<PreviewDraw> draws;  // opaque first, transparent last
    std::vector<PreviewMaterial> materials;
    std::vector<PreviewTexture> textures;
    // Face-feature preset guessed from the model file name (preview_mesh.cpp);
    // Generic when unknown. Capture ?facepreset= overrides it.
    FaceFeaturePreset face_preset = FaceFeaturePreset::Generic;
    // Glasses cheat pivot (normalized space): centre x/y of the glasses
    // bounds, z near the ear line (18% from the temple-end back of the
    // bounds toward the frame front -- rotating there swings the frame
    // to the camera side while the temple ends stay by the ears).
    // has_glasses is false when no glasses/lens material was found.
    bool has_glasses = false;
    float glasses_pivot[3] = {0, 0.89f, 0};
    float model_height = 1;  // metres before normalization (outline width)
    float radius = 0.6f;     // bounding radius around (0, 0.5, 0), normalized
};

} // namespace ergo::studio::plugins::asset_import
