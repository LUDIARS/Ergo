#pragma once

#include "preview_scene.h"

#include <filesystem>
#include <string>

namespace ergo::studio::plugins::asset_import {

// Build the drawable scene for the Visus preview, in normalized model space
// (XZ centred, feet y=0, head y=1). GLB files are read directly
// (glb_preview.h) so UVs, vertex colours, _OUTLINE normals, material extras
// and embedded textures survive for the cel shading; other formats go
// through the Pictor static importer and get plain materials.
PreviewScene preview_mesh(const std::filesystem::path& source, const std::string& bytes);

} // namespace ergo::studio::plugins::asset_import
