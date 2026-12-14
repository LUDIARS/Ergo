#include "street_geometry.h"
#include <algorithm>
#include <cmath>

namespace reel {
namespace {
using Style = ActorPath::Style;
constexpr unsigned box_triangles = 12;

struct Pose {
    Point3 position;
    float fx, fz;
    pictor::SharcTriGpu* triangles;

    void box(unsigned index, const Point3& center, const Point3& half) const {
        constexpr unsigned corners[][4] = {{0,4,6,2}, {1,3,7,5}, {0,1,5,4},
                                           {2,6,7,3}, {0,2,3,1}, {4,5,7,6}};
        constexpr unsigned indices[]{0, 1, 2, 0, 2, 3};
        for (unsigned face = 0; face < 6; ++face) {
            Point3 normal{};
            normal[face/2] = face%2 ? 1.f : -1.f;
            const auto encoded = pictor::sharc_oct32_encode(normal[0]*fz + normal[2]*fx,
                normal[1], normal[2]*fz - normal[0]*fx);
            for (unsigned i = 0; i < 2; ++i) {
                auto& mesh = triangles[index * box_triangles + face*2 + i];
                mesh.n0 = mesh.n1 = mesh.n2 = encoded;
                float* vertex[]{mesh.v0, mesh.v1, mesh.v2};
                for (unsigned c = 0; c < 3; ++c) {
                    const auto bits = corners[face][indices[i*3+c]];
                    const float x = center[0] + ((bits & 1) ? half[0] : -half[0]);
                    const float z = center[2] + ((bits & 4) ? half[2] : -half[2]);
                    vertex[c][0] = position[0] + x*fz + z*fx;
                    vertex[c][1] = position[1] + center[1] + ((bits & 2) ? half[1] : -half[1]);
                    vertex[c][2] = position[2] + z*fz - x*fx;
                }
            }
        }
    }

    void puddle(const Point3& half, unsigned seed) const {
        constexpr float tau = 6.28318531f;
        const auto normal = pictor::sharc_oct32_encode(0, 1, 0);
        for (unsigned i = 0; i < box_triangles; ++i) {
            auto& tri = triangles[i];
            tri.n0 = tri.n1 = tri.n2 = normal;
            std::copy(position.begin(), position.end(), tri.v0);
            float* rim[]{tri.v1, tri.v2};
            for (unsigned j = 0; j < 2; ++j) {
                const auto sector = (i+j) % box_triangles;
                const auto angle = tau * sector / box_triangles;
                const auto edge = .77f + .055f * static_cast<float>((seed+sector*7) % 5);
                rim[j][0] = position[0] + half[0]*edge*std::cos(angle);
                rim[j][1] = position[1];
                rim[j][2] = position[2] + half[2]*edge*std::sin(angle);
            }
        }
    }
};

void pose_person(const ActorPath& actor, const Pose& pose, double second) {
    const auto& route = actor.route;
    const auto dx = route.end[0]-route.start[0], dz = route.end[2]-route.start[2];
    const auto length = std::sqrt(dx*dx+dz*dz);
    const auto t = std::fmod(second, 24.0) - route.phase;
    const bool walking = route.motion == Motion::Walk ||
        (walk_signal(second) && t > 0 && t * route.speed < length);
    const auto stride = walking ? static_cast<float>(std::sin(second*stride_rate + actor.rank)*.23) : 0.f;
    const auto h = actor.half[1];
    pose.box(0, {0, 1.18f*h, 0}, {.208f, .34f*h, .13f});
    pose.box(1, {0, 1.66f*h, .014f}, {.123f, .145f*h, .11f});
    for (unsigned side = 0; side < 2; ++side) {
        const auto sign = side ? 1.f : -1.f;
        pose.box(2 + side, {sign*.10f, .427f*h + std::max(0.f, sign*stride)*.19f, sign*stride},
                 {.071f, .425f*h, .075f});
        pose.box(4 + side, {sign*.239f, 1.13f*h, -sign*stride*.52f}, {.052f, .29f*h, .063f});
    }
}

void pose_vehicle(const ActorPath& actor, const Pose& pose) {
    const auto [w, h, length] = actor.half;
    pose.box(0, {0, h*.67f, 0}, {w, h*.57f, length});
    pose.box(1, {0, h*1.41f, -length*.08f}, {w*.83f, h*.28f, length*.57f});
    for (unsigned side = 0; side < 2; ++side) {
        const auto sign = side ? 1.f : -1.f;
        pose.box(2 + side, {sign*w*.67f, h*.65f, length}, {w*.18f, h*.12f, .035f});
        pose.box(4 + side, {sign*w*.67f, h*.68f, -length}, {w*.18f, h*.11f, .035f});
        pose.box(6 + side, {sign*w*.91f, h*.33f, length*.62f}, {w*.14f, h*.32f, .31f});
        pose.box(8 + side, {sign*w*.91f, h*.33f, -length*.62f}, {w*.14f, h*.32f, .31f});
    }
    if (actor.style == Style::Taxi) {
        pose.box(10, {0, h*1.76f, 0}, {.24f, .075f, .13f});
    }
}
}

void pose_actor(const ActorPath& actor, double second, float rain, unsigned pedestrians, CityMesh& city) {
    const auto& route = actor.route;
    const auto point = street_position(route, second);
    auto dx = route.end[0]-route.start[0], dz = route.end[2]-route.start[2];
    if (route.motion == Motion::Crossing && static_cast<unsigned>(second / 24.0) % 2) {
        dx = -dx;
        dz = -dz;
    }
    const auto length = std::sqrt(dx*dx+dz*dz);
    const Pose pose{point, length > .01f ? dx/length : 0.f, length > .01f ? dz/length : 1.f,
                    city.triangles.data() + actor.first};
    if ((actor.style == Style::Person && actor.rank >= pedestrians) ||
        (actor.style == Style::Train && !train_visible(second)) ||
        (actor.style == Style::Puddle && rain < .05f)) {
        std::fill_n(pose.triangles, actor.boxes * box_triangles, pictor::SharcTriGpu{});
        return;
    }
    switch (actor.style) {
    case Style::Person: pose_person(actor, pose, second); break;
    case Style::Car: case Style::Bus: case Style::Taxi: pose_vehicle(actor, pose); break;
    case Style::Train:
        for (unsigned i = 0; i < 3; ++i) {
            const auto z = (static_cast<float>(i) - 1.f)*10.4f;
            pose.box(i*3, {0, 1.2f, z}, {1.19f, 1.13f, 5.02f});
            pose.box(i*3+1, {0, 1.65f, z}, {1.21f, .33f, 4.63f});
            pose.box(i*3+2, {0, 1.15f, z}, {1.21f, .10f, 4.9f});
        }
        break;
    case Style::Lamp:
        pose.box(0, {0, 2.6f, 0}, {.073f, 2.6f, .073f});
        pose.box(1, {0, 5.1f, .49f}, {.11f, .08f, .61f});
        pose.box(2, {0, 5.f, .97f}, {.27f, .06f, .20f});
        break;
    case Style::Signal:
        pose.box(0, {0, 1.68f, 0}, {.08f, 1.68f, .08f});
        pose.box(1, {0, 3.40f, 0}, {.21f, .43f, .17f});
        pose.box(2, {0, 3.58f, .175f}, {.11f, .11f, .012f});
        pose.box(3, {0, 3.23f, .175f}, {.11f, .11f, .012f});
        break;
    case Style::Sign:
        pose.box(0, {0, 3.35f, 0}, actor.half);
        pose.box(1, {-.37f, 3.39f, actor.half[2]}, {.33f, .07f, .04f});
        pose.box(2, {.41f, 3.22f, actor.half[2]}, {.38f, .045f, .04f});
        break;
    case Style::Puddle: pose.puddle(actor.half, actor.rank); break;
    default: pose.box(0, {}, actor.half); break;
    }
}
}
