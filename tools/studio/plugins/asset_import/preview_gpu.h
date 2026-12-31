#pragma once

#include "pose_camera.h"
#include "preview_mesh.h"
#include "pictor/surface/vulkan_context.h"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ergo::studio::plugins::asset_import {

// Vulkan side of the Visus preview. The pipeline, shaders and vertex buffer
// are cached across frames so the pose camera can redraw interactively
// (orbit / preset tween / breathing) instead of rebuilding everything for a
// single capture. The camera and pose deformation arrive per frame as push
// constants (PoseFrame, see pose_camera.h).
class PreviewRenderer {
public:
    PreviewRenderer(pictor::VulkanContext& vk, std::filesystem::path shaders);
    ~PreviewRenderer();
    PreviewRenderer(const PreviewRenderer&) = delete;
    PreviewRenderer& operator=(const PreviewRenderer&) = delete;

    // Draw one frame. `mesh_revision` identifies the vertex data: pass a new
    // value when the model changes so the cached buffer is rebuilt. With
    // capture=true the frame is also read back as a 192x192 PNG thumbnail.
    std::string draw(const std::vector<PreviewVertex>& vertices, std::uint64_t mesh_revision,
                     const PoseFrame& frame, bool capture);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace ergo::studio::plugins::asset_import
