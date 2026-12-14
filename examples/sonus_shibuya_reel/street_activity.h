#pragma once
#include "city_mesh.h"
#include "street_motion.h"

namespace reel {
struct ActorPath {
    StreetRoute route;
    Point3 half;
    uint32_t first;
    uint32_t boxes;
    unsigned rank;
    enum class Style { Person, Car, Bus, Taxi, Train, Sign, Lamp, Stripe, Walkway, Puddle, Rail, Signal } style;
};
class StreetActivity {
public:
    explicit StreetActivity(CityMesh& city);
    void update(double second, float rain, CityMesh& city);
    void update_materials(double second, float daylight, float rain, CityMesh& city) const;
    uint32_t first_triangle() const { return first_; }
    void write_sound_paths(const std::filesystem::path& path, float ground) const;
private:
    uint32_t first_;
    uint32_t first_material_;
    std::vector<ActorPath> paths_;
    std::array<StreetRoute, foot_sources + traffic_sources> sound_routes_{};
};
}
