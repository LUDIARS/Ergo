#pragma once

#include "pose_camera.h"
#include "preview_scene.h"
#include "pictor/surface/vulkan_context.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

namespace ergo::studio::plugins::asset_import {

// Vulkan side of the Visus preview. Draws a PreviewScene with the reference
// viewer's cel shading (asset_preview.vert/frag): per-material push
// constants, embedded textures, an outline pass (front-face culled,
// screen-space constant width; cel / cel+wire modes only), the
// barycentric wireframe display modes, the pose-camera deformation and
// the procedural SDF face features (face_feature.h; tessellated face draws
// fall back to the fragment SDF when the device cannot tessellate).
// The formula wireframe mode instead draws only the Eigenloft line
// segments (formula_wireframe.h, asset_preview_line.vert/frag, LINE_LIST),
// generated lazily once per scene revision and cached across mode
// switches. Pipelines, the vertex buffers and textures are cached across
// frames so the pose camera can redraw interactively.
class PreviewRenderer {
public:
    PreviewRenderer(pictor::VulkanContext& vk, std::filesystem::path shaders);
    ~PreviewRenderer();
    PreviewRenderer(const PreviewRenderer&) = delete;
    PreviewRenderer& operator=(const PreviewRenderer&) = delete;

    // Draw one frame. `scene_revision` identifies the scene data: pass a new
    // value when the model changes so cached buffers/textures are rebuilt.
    // With capture=true the frame is also read back as a 192x192 PNG.
    std::string draw(const PreviewScene& scene, std::uint64_t scene_revision,
                     const PreviewFrame& frame, bool capture);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::studio::plugins::asset_import
