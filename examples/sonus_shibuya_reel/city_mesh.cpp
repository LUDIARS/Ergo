#include "city_mesh.h"
#include <lorica/input_budget.hpp>
#include <pictor/data/model_importer.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace reel {
namespace {
using Point = std::array<double, 3>;
struct Triangle {
    pictor::SharcTriGpu gpu{};
    std::array<float, 3> center{};
    uint32_t material = 0;
};

// WGS84 tangent frame at the crossing. World axes are east, up, south.
Point local_position(const Point& rtc, const pictor::float3& gltf) {
    constexpr double pi = 3.14159265358979323846;
    constexpr double lat = 35.65948 * pi / 180;
    constexpr double lon = 139.70056 * pi / 180;
    constexpr double a = 6378137;
    constexpr double e2 = .00669437999014;
    const double sl = std::sin(lon), cl = std::cos(lon);
    const double sp = std::sin(lat), cp = std::cos(lat);
    const double n = a / std::sqrt(1 - e2 * sp * sp);
    const double x = rtc[0] + gltf.x - n * cp * cl;
    const double y = rtc[1] - gltf.z - n * cp * sl;
    const double z = rtc[2] + gltf.y - n * (1 - e2) * sp;
    return {-sl*x + cl*y, cp*cl*x + cp*sl*y + sp*z, sp*cl*x + sp*sl*y - cp*z};
}

void add_triangle(const pictor::ImportedModelPart& part, size_t offset, const Point& center,
                  uint32_t material, std::vector<Triangle>& triangles) {
    Point point[3];
    for (unsigned corner = 0; corner < 3; ++corner) {
        point[corner] = local_position(center, part.vertices.at(part.indices[offset + corner]).position);
        for (const auto value : point[corner]) {
            if (!std::isfinite(value) || std::abs(value) > 10000) {
                throw std::runtime_error("Invalid projected city coordinate");
            }
        }
    }
    const auto& a = point[0];
    const auto& b = point[1];
    const auto& c = point[2];
    const auto ux = b[0]-a[0], uy = b[1]-a[1], uz = b[2]-a[2];
    const auto vx = c[0]-a[0], vy = c[1]-a[1], vz = c[2]-a[2];
    const auto nx = uy*vz-uz*vy, ny = uz*vx-ux*vz, nz = ux*vy-uy*vx;
    const auto length = std::sqrt(nx*nx+ny*ny+nz*nz);
    if (length < 1e-8) return;
    Triangle tri{};
    float* vertices[] = {tri.gpu.v0, tri.gpu.v1, tri.gpu.v2};
    float* uv[] = {tri.gpu.uv0, tri.gpu.uv1, tri.gpu.uv2};
    for (unsigned corner = 0; corner < 3; ++corner) {
        const auto& source = part.vertices.at(part.indices[offset + corner]).texcoord;
        for (unsigned axis = 0; axis < 2; ++axis) {
            if (!std::isfinite(source[axis])) throw std::runtime_error("Invalid city UV");
            uv[corner][axis] = source[axis];
        }
    }
    for (unsigned axis = 0; axis < 3; ++axis) {
        for (unsigned corner = 0; corner < 3; ++corner) {
            vertices[corner][axis] = static_cast<float>(point[corner][axis]);
        }
        tri.center[axis] = static_cast<float>((a[axis]+b[axis]+c[axis])/3);
    }
    tri.gpu.n0 = tri.gpu.n1 = tri.gpu.n2 =
        pictor::sharc_oct32_encode(static_cast<float>(nx/length),
                                  static_cast<float>(ny/length), static_cast<float>(nz/length));
    tri.material = material;
    triangles.push_back(tri);
}

void build_node(CityMesh& city, std::vector<Triangle>& triangles, size_t first, size_t last) {
    pictor::SharcBvhNodeGpu node{};
    for (unsigned axis = 0; axis < 3; ++axis) {
        node.bmin[axis] = std::numeric_limits<float>::max();
        node.bmax[axis] = -node.bmin[axis];
        for (size_t i = first; i < last; ++i) {
            const auto& tri = triangles[i].gpu;
            node.bmin[axis] = std::min({node.bmin[axis], tri.v0[axis], tri.v1[axis], tri.v2[axis]});
            node.bmax[axis] = std::max({node.bmax[axis], tri.v0[axis], tri.v1[axis], tri.v2[axis]});
        }
    }
    const auto index = city.nodes.size();
    city.nodes.push_back(node);
    if (last - first <= 8) {
        city.nodes[index].left = static_cast<uint32_t>(first);
        city.nodes[index].count = static_cast<uint32_t>(last - first);
        return;
    }
    unsigned axis = 0;
    for (unsigned i = 1; i < 3; ++i) {
        if (node.bmax[i]-node.bmin[i] > node.bmax[axis]-node.bmin[axis]) axis = i;
    }
    const auto middle = first + (last - first) / 2;
    std::nth_element(triangles.begin() + first, triangles.begin() + middle, triangles.begin() + last,
                     [axis](const Triangle& a, const Triangle& b) { return a.center[axis] < b.center[axis]; });
    build_node(city, triangles, first, middle);
    city.nodes[index].left = static_cast<uint32_t>(city.nodes.size());
    build_node(city, triangles, middle, last);
}
}

pictor::SharcSceneUpload CityMesh::upload() const {
    return {nodes.data(), static_cast<uint32_t>(nodes.size()),
            triangles.data(), static_cast<uint32_t>(triangles.size()), material_ids.data(),
            materials.data(), static_cast<uint32_t>(materials.size()),
            photos.data(), atlas_edge, static_cast<uint32_t>(photos.size() / (atlas_edge*atlas_edge*4))};
}

CityMesh load_city(const std::filesystem::path& list) {
    CityMesh city;
    city.materials = {{{.41f, .42f, .45f}, .78f}, {{.095f, .105f, .12f}, .73f},
                      {{.35f, .31f, .26f}, .86f}};
    lorica::input_budget inputs({256u << 20, 512, 512, 1});
    lorica::input_budget faces({160u << 20, 1500000, 0, 1});
    if (std::filesystem::file_size(list) > (128u << 10)) {
        throw std::runtime_error("City list exceeds input budget");
    }
    std::ifstream stream(list);
    std::vector<Triangle> triangles;
    bool groups[2]{};
    for (std::string line; std::getline(stream, line);) {
        std::istringstream row(line);
        unsigned group, has_photo;
        std::string name;
        Point rtc{};
        const auto expected = "tile-" + std::to_string(512 - inputs.remaining().elements) + ".glb";
        if (!(row >> group >> name >> rtc[0] >> rtc[1] >> rtc[2] >> has_photo) ||
            (row >> std::ws && !row.eof()) || group > 1 || has_photo > 1 ||
            (has_photo && group != 0) || name != expected ||
            !std::all_of(rtc.begin(), rtc.end(), [](double value) {
                return std::isfinite(value) && std::abs(value) < 1e7;
            })) {
            throw std::runtime_error("Invalid city list row");
        }
        const auto tile = list.parent_path() / name;
        if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(tile)) ||
            !inputs.consume(std::filesystem::file_size(tile), 1, 1)) {
            throw std::runtime_error("Invalid city tile size or path");
        }
        const auto model = pictor::ModelImporter{}.import_file(tile);
        if (!model.success) throw std::runtime_error("Pictor could not import " + name + ": " + model.error_message);
        auto photo_material = building_material;
        if (has_photo) {
            constexpr auto bytes = atlas_edge * atlas_edge * 4;
            const auto layer = city.photos.size() / bytes;
            const auto photo = list.parent_path() /
                ("photo-" + std::to_string(511 - inputs.remaining().elements) + ".rgba");
            if (layer >= 64 || !std::filesystem::is_regular_file(std::filesystem::symlink_status(photo)) ||
                std::filesystem::file_size(photo) != bytes) {
                throw std::runtime_error("Invalid building photo layer");
            }
            const auto offset = city.photos.size();
            city.photos.resize(offset + bytes);
            std::ifstream image(photo, std::ios::binary);
            if (!image.read(reinterpret_cast<char*>(city.photos.data() + offset), bytes)) {
                throw std::runtime_error("Cannot read building photo layer");
            }
            photo_material = static_cast<uint32_t>(city.materials.size());
            city.materials.push_back({{1.f, 1.f, 1.f}, .69f, 0, static_cast<float>(layer + 1)});
        }
        groups[group] = true;
        bool used_photo = false;
        for (const auto& part : model.parts) {
            auto material = group ? road_material : building_material;
            if (has_photo && model.materials.at(part.material_slot).name == "ReelPhoto") {
                used_photo = true;
                material = photo_material;
            }
            const auto count = part.indices.size() / 3;
            if (part.indices.size() % 3 || count > faces.remaining().elements ||
                !faces.consume(count * sizeof(Triangle), count, 0)) {
                throw std::runtime_error("City exceeds the triangle budget");
            }
            for (size_t i = 0; i < part.indices.size(); i += 3) {
                add_triangle(part, i, rtc, material, triangles);
            }
        }
        if (has_photo && !used_photo) throw std::runtime_error("Lost building photo material");
    }
    if (!stream.eof() || !groups[0] || !groups[1] || triangles.empty() || city.photos.empty()) {
        throw std::runtime_error("Incomplete city geometry");
    }
    build_node(city, triangles, 0, triangles.size());
    for (const auto& tri : triangles) {
        city.triangles.push_back(tri.gpu);
        city.material_ids.push_back(tri.material);
    }
    return city;
}
}
