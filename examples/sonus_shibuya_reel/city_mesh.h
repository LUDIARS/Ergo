#pragma once
#include <pictor/gi/sharc_config.h>
#include <filesystem>
#include <vector>

namespace reel {
struct CityMesh {
    std::vector<pictor::SharcBvhNodeGpu> nodes;
    std::vector<pictor::SharcTriGpu> triangles;
    std::vector<uint32_t> material_ids;
    std::vector<pictor::SharcMaterialGpu> materials;
    pictor::SharcSceneUpload upload() const;
};
CityMesh load_city(const std::filesystem::path& list);
}
