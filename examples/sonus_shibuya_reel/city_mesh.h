#pragma once
#include <pictor/gi/sharc_config.h>
#include <filesystem>
#include <vector>

namespace reel {
inline constexpr uint32_t building_material = 0;
inline constexpr uint32_t road_material = 1;
inline constexpr uint32_t sidewalk_material = 2;
inline constexpr uint32_t atlas_edge = 1024;
struct CityMesh {
    std::vector<pictor::SharcBvhNodeGpu> nodes;
    std::vector<pictor::SharcTriGpu> triangles;
    std::vector<uint32_t> material_ids;
    std::vector<pictor::SharcMaterialGpu> materials;
    std::vector<uint8_t> photos;
    pictor::SharcSceneUpload upload() const;
};
CityMesh load_city(const std::filesystem::path& list);
}
