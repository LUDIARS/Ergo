#pragma once

#include "pictor/core/types.h"
#include <filesystem>
#include <string>
#include <vector>

namespace ergo::studio::plugins::asset_import {

struct PreviewVertex {
    pictor::float3 position;
    pictor::float3 color;
};

// Vertices in normalized model space: XZ centred, feet y=0, head y=1,
// colour flat-lit on the CPU. Camera and pose deformation are applied by
// asset_preview.vert from the push constants built in pose_camera.h.
std::vector<PreviewVertex> preview_mesh(const std::filesystem::path& source, const std::string& bytes);

// Bounding-sphere radius around (0, 0.5, 0), for fitting the pose camera.
float preview_radius(const std::vector<PreviewVertex>& vertices);

} // namespace ergo::studio::plugins::asset_import
