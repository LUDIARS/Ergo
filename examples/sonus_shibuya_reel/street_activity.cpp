#include "street_activity.h"
#include "timeline.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <fstream>
#include <iomanip>
#include <stdexcept>

namespace reel {
namespace {
using Point = std::array<float, 3>;
Point nearest_road(const CityMesh& city, float x, float z) {
    Point result{x, 0, z};
    float best = std::numeric_limits<float>::max();
    for (size_t i = 0; i < city.triangles.size(); ++i) {
        if (city.material_ids[i] != 1) continue;
        const auto& t = city.triangles[i];
        const auto tx = (t.v0[0]+t.v1[0]+t.v2[0])/3;
        const auto tz = (t.v0[2]+t.v1[2]+t.v2[2])/3;
        const auto distance = (tx-x)*(tx-x) + (tz-z)*(tz-z);
        if (distance < best) {
            best = distance;
            result = {tx, (t.v0[1]+t.v1[1]+t.v2[1])/3, tz};
        }
    }
    return result;
}
void box(Point center, const Point& half, pictor::SharcTriGpu* output) {
    constexpr unsigned corners[][4] = {{0,4,6,2}, {1,3,7,5}, {0,1,5,4},
                                      {2,6,7,3}, {0,2,3,1}, {4,5,7,6}};
    constexpr unsigned indices[]{0, 1, 2, 0, 2, 3};
    for (unsigned face = 0; face < 6; ++face) {
        Point normal{};
        normal[face/2] = face%2 ? 1.f : -1.f;
        const auto encoded = pictor::sharc_oct32_encode(normal[0], normal[1], normal[2]);
        for (unsigned tri = 0; tri < 2; ++tri) {
            auto& mesh = output[face*2+tri];
            mesh.n0 = mesh.n1 = mesh.n2 = encoded;
            float* vertices[]{mesh.v0, mesh.v1, mesh.v2};
            for (unsigned c = 0; c < 3; ++c) {
                const auto bits = corners[face][indices[tri*3+c]];
                for (unsigned axis = 0; axis < 3; ++axis) {
                    vertices[c][axis] = center[axis] + ((bits >> axis & 1) ? half[axis] : -half[axis]);
                }
            }
        }
    }
}
}

StreetActivity::StreetActivity(CityMesh& city) : first_(static_cast<uint32_t>(city.triangles.size())) {
    constexpr uint32_t people = 28;
    city.materials.push_back({{.13f, .32f, .49f}, .75f});
    city.materials.push_back({{.54f, .22f, .11f}, .8f});
    city.materials.push_back({{.17f, .3f, .32f}, .22f});
    city.materials.push_back({{.85f, .14f, .43f}, .24f, 0, 0, 1.4f});
    city.materials.push_back({{.02f, .62f, .85f}, .24f, 0, 0, 1.4f});
    city.materials.push_back({{.73f, .76f, .74f}, .8f});
    city.materials.push_back({{.28f, .32f, .37f}, .44f});
    for (uint32_t i = 0; i < people; ++i) {
        const float shift = static_cast<float>(i % 7) * 1.45f;
        const float block = static_cast<float>(i / 7) * 13.f;
        paths_.push_back({nearest_road(city, 4.f-block, 8.f-shift-block/2),
                          nearest_road(city, -12.f-block, -8.f-shift-block/2),
                          {.23f, .79f, .18f}, .68f + static_cast<float>(i % 5)*.14f, 2+i%2});
    }
    paths_.push_back({nearest_road(city, 20, 8), nearest_road(city, -45, -29), {1.08f, .62f, 2.2f}, 8.f, 4});
    paths_.push_back({nearest_road(city, -63, -31), nearest_road(city, 18, 13), {1.3f, 1.5f, 4.1f}, 6.f, 4});
    for (unsigned i = 0; i < 8; ++i) {
        auto position = nearest_road(city, 6.f-i*6.f, 2.f-i*4.25f);
        position[2] -= 1.5f + static_cast<float>(i%2)*2.1f;
        paths_.push_back({position, position, {1.25f, .5f, .14f}, 0.f, 5+i%2});
    }
    const auto crossing = nearest_road(city, 3.f, 4.f);
    for (unsigned i = 0; i < 8; ++i) {
        auto pos = crossing;
        pos[0] += (static_cast<float>(i) - 3.5f) * .79f;
        paths_.push_back({pos, pos, {.22f, .02f, 2.1f}, 0.f, 7});
    }
    auto rail = nearest_road(city, -15.f, -27.f);
    rail[1] += 6.f;
    auto rail_end = rail;
    rail[0] += 30.f;
    rail_end[0] -= 60.f;
    paths_.push_back({rail, rail_end, {7.8f, 1.2f, 1.2f}, 20.f, 8});
    auto track = rail;
    track[0] -= 45.f;
    paths_.push_back({track, track, {46.f, .32f, 1.5f}, 0.f, 9});
    city.materials.push_back({{.33f, .32f, .31f}, .77f});
    triangles_.resize(paths_.size() * 12);
    const auto& initial = at(0);
    city.triangles.insert(city.triangles.end(), initial.begin(), initial.end());
    pictor::SharcBvhNodeGpu moving{};
    std::fill_n(moving.bmin, 3, std::numeric_limits<float>::max());
    std::fill_n(moving.bmax, 3, -std::numeric_limits<float>::max());
    for (const auto& actor : paths_) {
        city.material_ids.insert(city.material_ids.end(), 12, actor.material);
        for (unsigned axis = 0; axis < 3; ++axis) {
            moving.bmin[axis] = std::min(moving.bmin[axis],
                std::min(actor.start[axis], actor.end[axis]) - actor.half[axis]);
            moving.bmax[axis] = std::max(moving.bmax[axis],
                std::max(actor.start[axis], actor.end[axis]) + actor.half[axis] + (axis == 1 ? 6.f : 0.f));
        }
    }
    moving.left = first_;
    moving.count = static_cast<uint32_t>(initial.size());
    auto root = city.nodes.front();
    for (auto& node : city.nodes) {
        if (!node.count) ++node.left;
    }
    root.left = static_cast<uint32_t>(city.nodes.size() + 1);
    root.count = 0;
    for (unsigned axis = 0; axis < 3; ++axis) {
        root.bmin[axis] = std::min(root.bmin[axis], moving.bmin[axis]);
        root.bmax[axis] = std::max(root.bmax[axis], moving.bmax[axis]);
    }
    city.nodes.insert(city.nodes.begin(), root);
    city.nodes.push_back(moving);
}

const std::vector<pictor::SharcTriGpu>& StreetActivity::at(double second) {
    const auto scene = cue_at(second);
    const auto density = transition(second, scene, &Cue::crowd);
    for (size_t i = 0; i < paths_.size(); ++i) {
        const auto& actor = paths_[i];
        const auto dx = actor.end[0] - actor.start[0];
        const auto dz = actor.end[2] - actor.start[2];
        const auto duration = std::max(3.f, std::sqrt(dx*dx+dz*dz));
        const auto phase = std::fmod(second * actor.speed / duration + i * .137, 1.0);
        const auto blend = static_cast<float>(phase);
        Point point{};
        for (unsigned axis = 0; axis < 3; ++axis) {
            point[axis] = actor.start[axis] + blend * (actor.end[axis] - actor.start[axis]);
        }
        point[1] += actor.speed || actor.material >= 7 ? actor.half[1] : 3.4f;
        Point half = actor.half;
        if (actor.material < 4 && (i % 14) >= 14*density) half = {};
        if (actor.material == 8) {
            const auto train = static_cast<float>((second - 54.0) / 5.0);
            point[0] = actor.start[0] + std::clamp(train, 0.f, 1.f) * dx;
            if (train < 0 || train > 1) half = {};
        }
        box(point, half, triangles_.data() + i*12);
    }
    return triangles_;
}

void StreetActivity::write_sound_paths(const std::filesystem::path& path, float ground) const {
    std::ofstream stream(path);
    stream << std::setprecision(std::numeric_limits<float>::max_digits10);
    for (const unsigned index : {0u, 3u, 6u, 9u, 12u, 15u, 18u, 21u, 28u, 29u}) {
        const auto& actor = paths_.at(index);
        for (const auto& p : {actor.start, actor.end}) {
            stream << p[0] << ' ' << p[1]-ground << ' ' << p[2] << ' ';
        }
        stream << actor.speed << '\n';
    }
    stream.close();
    if (!stream) throw std::runtime_error("Cannot write street sound paths");
}
}
