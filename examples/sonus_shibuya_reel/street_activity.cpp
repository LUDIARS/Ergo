#include "street_activity.h"
#include "street_geometry.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <stdexcept>

namespace reel {
namespace {
using Style = ActorPath::Style;
enum Material : uint32_t {
    Ink, Blue, Rust, Cream, Fern, Plum, Skin, Denim, Glass, Car, Bus, Taxi, Train,
    WhiteLight, RedLight, SignPink, SignTeal, SignGold, Letter, Stripe, Rail, PuddlePink,
    PuddleBlue, Stop, Go
};
constexpr unsigned box_triangles = 12;

Point3 on_street(const CityMesh& city, float x, float z) {
    float best = std::numeric_limits<float>::max();
    float height = 0.f;
    for (size_t i = 0; i < city.material_ids.size(); ++i) {
        if (city.material_ids[i] != road_material) continue;
        const auto& t = city.triangles[i];
        const auto bx = t.v1[0]-t.v0[0], bz = t.v1[2]-t.v0[2];
        const auto cx = t.v2[0]-t.v0[0], cz = t.v2[2]-t.v0[2];
        const auto det = bx*cz-bz*cx;
        if (std::abs(det) > 1e-6f) {
            const auto u = ((x-t.v0[0])*cz-(z-t.v0[2])*cx)/det;
            const auto v = (bx*(z-t.v0[2])-bz*(x-t.v0[0]))/det;
            if (u >= 0 && v >= 0 && u+v <= 1) {
                return {x, t.v0[1] + u*(t.v1[1]-t.v0[1]) + v*(t.v2[1]-t.v0[1]), z};
            }
        }
        const auto dx = (t.v0[0]+t.v1[0]+t.v2[0])/3-x;
        const auto dz = (t.v0[2]+t.v1[2]+t.v2[2])/3-z;
        const auto distance = dx*dx + dz*dz;
        if (distance < best) {
            best = distance;
            height = (t.v0[1]+t.v1[1]+t.v2[1])/3;
        }
    }
    return {x, height, z};
}

void extend_bounds(pictor::SharcBvhNodeGpu& node, const float* low, const float* high) {
    for (unsigned axis = 0; axis < 3; ++axis) {
        node.bmin[axis] = std::min(node.bmin[axis], low[axis]);
        node.bmax[axis] = std::max(node.bmax[axis], high[axis]);
    }
}

void clear_bounds(pictor::SharcBvhNodeGpu& node) {
    std::fill_n(node.bmin, 3, std::numeric_limits<float>::max());
    std::fill_n(node.bmax, 3, -std::numeric_limits<float>::max());
}

void add_actor_tree(CityMesh& city, const std::vector<ActorPath>& paths, size_t first, size_t last) {
    const auto node = city.nodes.size();
    city.nodes.emplace_back();
    if (last - first == 1) {
        const auto& actor = paths[first];
        auto& leaf = city.nodes[node];
        leaf.left = actor.first;
        leaf.count = actor.boxes * box_triangles;
        const auto radius = std::max(1.4f, std::hypot(actor.half[0], actor.half[2]) + .2f);
        for (unsigned axis = 0; axis < 3; ++axis) {
            const auto a = actor.route.start[axis];
            const auto b = actor.route.motion == Motion::Idle ? a : actor.route.end[axis];
            leaf.bmin[axis] = std::min(a, b) - (axis == 1 ? .5f : radius);
            leaf.bmax[axis] = std::max(a, b) + (axis == 1 ? 5.4f : radius);
        }
        return;
    }
    const auto middle = first + (last - first) / 2;
    add_actor_tree(city, paths, first, middle);
    city.nodes[node].left = static_cast<uint32_t>(city.nodes.size());
    add_actor_tree(city, paths, middle, last);
    auto& parent = city.nodes[node];
    clear_bounds(parent);
    for (const auto child : {node+1, static_cast<size_t>(parent.left)}) {
        extend_bounds(parent, city.nodes[child].bmin, city.nodes[child].bmax);
    }
}
}

StreetActivity::StreetActivity(CityMesh& city)
    : first_(static_cast<uint32_t>(city.triangles.size())),
      first_material_(static_cast<uint32_t>(city.materials.size())) {
    const pictor::SharcMaterialGpu surfaces[]{
        {{.037f,.04f,.055f},.85f}, {{.11f,.38f,.73f},.7f}, {{.65f,.19f,.11f},.7f},
        {{.71f,.67f,.50f},.78f}, {{.17f,.49f,.25f},.73f}, {{.48f,.24f,.48f},.72f},
        {{.67f,.42f,.28f},.8f}, {{.063f,.10f,.19f},.67f}, {{.07f,.15f,.22f},.17f},
        {{.37f,.51f,.60f},.2f}, {{.14f,.50f,.58f},.33f}, {{.94f,.59f,.13f},.25f},
        {{.78f,.81f,.83f},.38f}, {{1.f,.82f,.58f},.25f,0,0,1.4f},
        {{.95f,.038f,.016f},.21f,0,0,1.2f},
        {{.88f,.11f,.35f},.31f}, {{.046f,.55f,.68f},.31f}, {{.98f,.48f,.16f},.28f},
        {{1.f,.94f,.8f},.29f}, {{.78f,.77f,.66f},.56f}, {{.20f,.24f,.29f},.48f},
        {{.25f,.023f,.074f},.07f}, {{.018f,.11f,.21f},.07f},
        {{.9f,.028f,.015f},.29f}, {{.021f,.88f,.20f},.29f}
    };
    city.materials.insert(city.materials.end(), std::begin(surfaces), std::end(surfaces));
    auto cursor = first_;
    const auto add = [&](StreetRoute route, Point3 half, Style style, unsigned rank,
                         std::initializer_list<uint32_t> materials) {
        const auto boxes = static_cast<uint32_t>(materials.size());
        paths_.push_back({route, half, cursor, boxes, rank, style});
        cursor += boxes * box_triangles;
        for (const auto m : materials) {
            city.material_ids.insert(city.material_ids.end(), box_triangles, m);
        }
    };
    const auto absolute = [this](Material material) { return first_material_ + material; };
    for (unsigned i = 0; i < crowd_capacity; ++i) {
        const auto lane = i % 8;
        const auto line = static_cast<float>(i / 8);
        const float side = lane % 2 ? 1.f : -1.f;
        const float jitter = static_cast<float>((i * 31u) % 17u) / 17.f;
        StreetRoute route;
        if (lane < 4) {
            const float dx = (lane < 2 ? -.45f : .56f) + side*.17f;
            const float x = 2.f + line*.24f + (lane < 2 ? 5.f : -7.f);
            const float z = 6.f - line*.19f + static_cast<float>(lane)*2.5f;
            route = {on_street(city, x+dx*7, z-7), on_street(city, x-dx*7, z+7),
                     1.68f+jitter*.23f, jitter*1.06f, Motion::Crossing};
            if (side < 0) std::swap(route.start, route.end);
        } else {
            const float x = 15.f + side*(5.5f + static_cast<float>(lane/2)*1.6f);
            const float z = 14.f - side*2.f + (jitter-.5f)*4.f;
            route = {on_street(city, x, z), on_street(city, x-69.f, z-42.f),
                     .96f+jitter*.64f, (line+jitter)/40.f, Motion::Walk};
            if (side > 0) std::swap(route.start, route.end);
        }
        if (i < foot_sources) sound_routes_[i] = route;
        const auto coat = first_material_ + Blue + (i*13 + i/8) % 5;
        add(route, {.27f, .84f+jitter*.16f, .27f}, Style::Person, i,
            {coat, absolute(Skin), absolute(Denim), absolute(Denim), coat, coat});
    }
    for (unsigned i = 0; i < 12; ++i) {
        const auto side = i % 2 ? 1.f : -1.f;
        StreetRoute route{on_street(city, 39.f+side*2.3f, 30.f-side*2.9f),
                          on_street(city, -79.f+side*2.3f, -46.f-side*2.9f),
                          5.3f+static_cast<float>(i%3)*.8f,
                          static_cast<float>(i/2)/6.f + (i%2 ? .07f : 0.f), Motion::Traffic};
        if (side < 0) std::swap(route.start, route.end);
        if (i < traffic_train) sound_routes_[foot_sources+i] = route;
        const auto glass = absolute(Glass), head = absolute(WhiteLight), tail = absolute(RedLight), tire = absolute(Ink);
        if (i % 3 == 1) {
            add(route, {1.16f, 1.63f, 4.7f}, Style::Bus, i,
                {absolute(Bus),glass,head,head,tail,tail,tire,tire,tire,tire});
        } else if (i % 3 == 2) {
            add(route, {.94f, .92f, 2.14f}, Style::Taxi, i,
                {absolute(Taxi),glass,head,head,tail,tail,tire,tire,tire,tire,head});
        } else {
            add(route, {.91f, .87f, 2.00f}, Style::Car, i,
                {absolute(Car),glass,head,head,tail,tail,tire,tire,tire,tire});
        }
    }
    auto rail = on_street(city, -15.f, -27.f);
    rail[1] += 6.f;
    const StreetRoute train{{rail[0]+40,rail[1],rail[2]}, {rail[0]-67,rail[1],rail[2]}, 21.4f, 0, Motion::Train};
    sound_routes_[foot_sources+traffic_train] = train;
    const auto train_body = absolute(Train), windows = absolute(Glass), livery = absolute(Bus);
    add(train, {1.2f, 1.2f, 15.6f}, Style::Train, 0,
        {train_body,windows,livery,train_body,windows,livery,train_body,windows,livery});
    add({{rail[0]-12,rail[1]-.28f,rail[2]}, {rail[0]+15,rail[1]-.28f,rail[2]}},
        {1.47f,.28f,73.f}, Style::Rail, 0, {absolute(Rail)});
    for (unsigned i = 0; i < 12; ++i) {
        const auto x = 17.f-static_cast<float>(i)*7.f;
        const auto z = 12.f-static_cast<float>(i)*4.5f;
        for (const auto side : {-1.f, 1.f}) {
            const auto p = on_street(city, x+side*5.2f, z-side*7.4f);
            const Point3 direction{p[0]-7.f, p[1], p[2]-4.5f};
            add({p,direction}, {1.35f,.08f,4.13f}, Style::Walkway, 0, {sidewalk_material});
            if (i % 2 == 0) {
                add({p,p}, {}, Style::Lamp, 0, {absolute(Ink),absolute(Ink),absolute(WhiteLight)});
                auto sign = on_street(city, p[0]+side*1.7f, p[2]-side*2.7f);
                add({sign,sign}, {1.05f,.43f,.085f}, Style::Sign, 0,
                    {first_material_ + SignPink + i/2%3,absolute(Letter),absolute(Letter)});
                auto wet = on_street(city, p[0]-side*.9f, p[2]+side*3.f);
                wet[1] += .055f;
                add({wet,wet}, {.34f,.008f,1.52f}, Style::Puddle, i,
                    {absolute(side > 0 ? PuddlePink : PuddleBlue)});
            }
        }
    }
    for (unsigned crossing = 0; crossing < 2; ++crossing) {
        for (unsigned i = 0; i < 12; ++i) {
            auto p = on_street(city, 7.f + static_cast<float>(i)*.73f - crossing*16.f,
                               3.f - static_cast<float>(i)*.18f - crossing*7.f);
            p[1] += .068f;
            add({p,p}, {.23f, .013f, 2.5f}, Style::Stripe, 0, {absolute(Stripe)});
        }
        const auto p = on_street(city, 14.f - crossing*17.f, 7.f-crossing*8.f);
        add({p,p}, {}, Style::Signal, 0, {absolute(Ink),absolute(Ink),absolute(Stop),absolute(Go)});
    }
    city.triangles.resize(cursor);
    // Pictor uploads BVH nodes once. Each leaf encloses an actor's swept route.
    std::stable_sort(paths_.begin(), paths_.end(), [](const ActorPath& a, const ActorPath& b) {
        return a.route.start[0]+a.route.end[0] < b.route.start[0]+b.route.end[0];
    });
    auto root = city.nodes.front();
    for (auto& node : city.nodes) if (!node.count) ++node.left;
    const auto first_node = static_cast<uint32_t>(city.nodes.size() + 1);
    root.left = first_node;
    root.count = 0;
    city.nodes.insert(city.nodes.begin(), root);
    add_actor_tree(city, paths_, 0, paths_.size());
    extend_bounds(city.nodes[0], city.nodes[first_node].bmin, city.nodes[first_node].bmax);
    update(0, 0.f, city);
}

void StreetActivity::update(double second, float rain, CityMesh& city) {
    const auto pedestrians = pedestrian_count(second);
    for (const auto& actor : paths_) pose_actor(actor, second, rain, pedestrians, city);
}

void StreetActivity::update_materials(double second, float daylight, float rain, CityMesh& city) const {
    city.materials[road_material].roughness = .77f-.69f*rain;
    city.materials[sidewalk_material].roughness = .86f-.43f*rain;
    const auto emissive = [&](Material material, float intensity) {
        city.materials[first_material_+material].emissive = intensity;
    };
    const auto dark = 1.f-daylight;
    emissive(WhiteLight, .55f+3.6f*dark);
    emissive(SignPink, .25f+4.f*dark);
    emissive(SignTeal, .25f+3.7f*dark);
    emissive(SignGold, .19f+3.2f*dark);
    emissive(Letter, .36f+2.5f*dark);
    emissive(PuddlePink, 1.7f*dark*rain);
    emissive(PuddleBlue, 1.8f*dark*rain);
    emissive(Stop, walk_signal(second) ? 0.f : 3.f);
    emissive(Go, walk_signal(second) ? 3.f : 0.f);
}

void StreetActivity::write_sound_paths(const std::filesystem::path& path, float ground) const {
    std::ofstream stream(path);
    stream.precision(std::numeric_limits<float>::max_digits10);
    for (const auto& route : sound_routes_) {
        for (const auto& p : {route.start, route.end}) {
            stream << p[0] << ' ' << p[1]-ground << ' ' << p[2] << ' ';
        }
        stream << route.speed << ' ' << route.phase << ' ' << static_cast<unsigned>(route.motion) << '\n';
    }
    stream.close();
    if (!stream) throw std::runtime_error("Cannot write street sound paths");
}
}
