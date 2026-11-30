#pragma once
#include "city_mesh.h"
#include <array>

namespace reel {
struct ActorPath {
    std::array<float, 3> start;
    std::array<float, 3> end;
    std::array<float, 3> half;
    float speed;
    uint32_t material;
};
class StreetActivity {
public:
    explicit StreetActivity(CityMesh& city);
    const std::vector<pictor::SharcTriGpu>& at(double second);
    uint32_t first_triangle() const { return first_; }
    void write_sound_paths(const std::filesystem::path& path, float ground) const;
private:
    uint32_t first_;
    std::vector<ActorPath> paths_;
    std::vector<pictor::SharcTriGpu> triangles_;
};
}
