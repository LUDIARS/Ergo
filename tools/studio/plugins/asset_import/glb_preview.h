#pragma once

#include "preview_scene.h"

#include <string>

namespace ergo::studio::plugins::asset_import {

// Load a GLB (binary glTF 2.0) straight into a PreviewScene, preserving
// what Pictor's static import drops: UVs, vertex colours, _OUTLINE,
// material extras (base/shade/line/bias/rim/alpha/tex/flat/double/crystal),
// embedded textures and skinning (applied on the CPU in rest pose).
//
// Throws std::runtime_error on malformed or unsupported input (not a GLB,
// external buffers, sparse accessors, no triangles, size limits exceeded).
// A texture that cannot be decoded (JPEG, interlaced or 16-bit PNG, ...)
// is not an error: the material falls back to its base colour
// (texture == -1), as if the map were absent.
PreviewScene load_glb_preview(const std::string& bytes);

} // namespace ergo::studio::plugins::asset_import
