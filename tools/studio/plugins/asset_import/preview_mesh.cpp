#include "preview_mesh.h"
#include "glb_preview.h"
#include "model_analysis.h"
#include "static_model_source.h"

#include "pictor/animation/fbx_importer.h"
#include "pictor/core/transform_math.h"

#include <lorica/input_budget.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace ergo::studio::plugins::asset_import {
namespace {
using pictor::float3;

double dot(const float3& a, const float3& b) {
    return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y +
           static_cast<double>(a.z) * b.z;
}

float3 cross(const float3& a, const float3& b) {
    return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}

struct Triangle {
    std::array<float3, 3> points;
    float3 normal;
    int material = 0;
};

constexpr std::size_t kMaxPreviewTriangles = 500000;

Triangle make_triangle(const std::array<float3, 3>& points, int material) {
    const auto n = cross(points[1] - points[0], points[2] - points[0]);
    const auto len = std::sqrt(dot(n, n));
    const float3 normal = len > 0 && std::isfinite(len)
        ? float3{static_cast<float>(n.x / len), static_cast<float>(n.y / len),
                 static_cast<float>(n.z / len)}
        : float3{0, 1, 0};
    return {points, normal, material};
}

void charge_triangle(lorica::input_budget& budget) {
    if (!budget.consume(sizeof(Triangle), 1, 1)) throw std::runtime_error("preview triangle limit exceeded");
}

float3 preview_point(const float3& position) {
    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z)) {
        throw std::runtime_error("non-finite model preview vertex");
    }
    return position;
}

// Pictor path (FBX/OBJ/glTF): the static importer keeps positions and a
// material base colour only, so these get plain cel materials (shade tinted
// from base, no texture, no outline). GLB takes the direct path instead.
struct PictorScene {
    std::vector<Triangle> triangles;
    std::vector<PreviewMaterial> materials;
};

int material_for(PictorScene& scene, const float3& color) {
    PreviewMaterial material;
    material.base[0] = color.x;
    material.base[1] = color.y;
    material.base[2] = color.z;
    for (int i = 0; i < 3; ++i) material.shade[i] = material.base[i] * 0.72f;
    scene.materials.push_back(material);
    return static_cast<int>(scene.materials.size()) - 1;
}

PictorScene triangles(const pictor::FBXScene& scene) {
    lorica::input_budget budget({kMaxPreviewTriangles * sizeof(Triangle), kMaxPreviewTriangles, kMaxPreviewTriangles, 1});
    PictorScene result;
    for (const auto id : scene.ids_of_type(pictor::FBXObjectType::GEOMETRY)) {
        const auto* mesh = scene.triangulate(id);
        if (!mesh) continue;
        auto transform = pictor::float4x4::identity();
        std::vector<const pictor::FBXMaterial*> materials;
        for (const auto parent : scene.parents_of(id)) {
            const auto* model = scene.get(parent);
            if (!model || !model->model) continue;
            transform = scene.evaluate_world_transform(parent);
            for (const auto child : scene.children_of(parent)) {
                const auto* material = scene.get(child);
                if (material && material->material) materials.push_back(material->material.get());
            }
            break;
        }
        std::vector<int> slots;
        for (const auto* m : materials) slots.push_back(material_for(result, m->diffuse));
        const int fallback = material_for(result, {.68f, .74f, .85f});
        for (std::size_t i = 0; i < mesh->indices.size() / 3; ++i) {
            charge_triangle(budget);
            std::array<float3, 3> points{};
            for (std::size_t k = 0; k < 3; ++k) {
                const auto index = mesh->indices[i*3 + k];
                if (index < 0 || static_cast<std::size_t>(index) >= mesh->positions.size()) {
                    throw std::runtime_error("invalid FBX mesh index");
                }
                const auto p = pictor::transform_math::transform_point(transform,
                    mesh->positions[static_cast<std::size_t>(index)]);
                points[k] = preview_point({p.x, p.y, p.z});
            }
            int material = fallback;
            if (i < mesh->material_per_tri.size()) {
                const auto slot = static_cast<std::size_t>(mesh->material_per_tri[i]);
                if (slot < slots.size()) material = slots[slot];
            }
            result.triangles.push_back(make_triangle(points, material));
        }
    }
    return result;
}

PictorScene triangles(const pictor::ModelImportResult& model) {
    lorica::input_budget budget({kMaxPreviewTriangles * sizeof(Triangle), kMaxPreviewTriangles, kMaxPreviewTriangles, 1});
    PictorScene result;
    std::vector<int> slots;
    for (const auto& m : model.materials)
        slots.push_back(material_for(result, {m.base_color[0], m.base_color[1], m.base_color[2]}));
    for (const auto& part : model.parts) {
        const int material = slots.at(part.material_slot);
        for (std::size_t i = 0; i < part.indices.size() / 3; ++i) {
            charge_triangle(budget);
            std::array<float3, 3> points{};
            for (std::size_t k = 0; k < 3; ++k) {
                points[k] = preview_point(part.vertices.at(part.indices[i * 3 + k]).position);
            }
            result.triangles.push_back(make_triangle(points, material));
        }
    }
    return result;
}

PictorScene fbx_triangles(const std::string& bytes) {
    const pictor::FBXImporter loader;
    const auto model = loader.import_memory(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    if (!model.success || !model.scene) throw std::runtime_error(model.error_message);
    return triangles(*model.scene);
}

PreviewScene normalize(PictorScene source) {
    if (source.triangles.empty()) throw std::runtime_error("model has no drawable triangles");
    auto low = source.triangles.front().points[0];
    auto high = low;
    for (const auto& triangle : source.triangles) for (const auto& p : triangle.points) {
        low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
        high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
    }
    const double width = static_cast<double>(high.x) - low.x;
    const double depth = static_cast<double>(high.z) - low.z;
    double height = static_cast<double>(high.y) - low.y;
    if (!(height > 1e-9)) height = std::max({width, depth, 1e-9});
    const double centre_x = low.x + width / 2;
    const double centre_z = low.z + depth / 2;

    PreviewScene scene;
    scene.materials = std::move(source.materials);
    scene.model_height = static_cast<float>(height);
    scene.vertices.reserve(source.triangles.size() * 3);
    // Group consecutive same-material triangles into draw ranges; sort by
    // material so ranges stay few.
    std::stable_sort(source.triangles.begin(), source.triangles.end(),
                     [](const Triangle& a, const Triangle& b) { return a.material < b.material; });
    for (const auto& triangle : source.triangles) {
        if (scene.draws.empty() || scene.draws.back().material != triangle.material) {
            scene.draws.push_back({static_cast<uint32_t>(scene.vertices.size()), 0,
                                   triangle.material});
        }
        scene.draws.back().count += 3;
        for (const auto& p : triangle.points) {
            PreviewVertex vertex{};
            vertex.position[0] = static_cast<float>((p.x - centre_x) / height);
            vertex.position[1] = static_cast<float>((p.y - low.y) / height);
            vertex.position[2] = static_cast<float>((p.z - centre_z) / height);
            vertex.normal[0] = triangle.normal.x;
            vertex.normal[1] = triangle.normal.y;
            vertex.normal[2] = triangle.normal.z;
            vertex.color[0] = vertex.color[1] = vertex.color[2] = vertex.color[3] = 1.0f;
            vertex.uv[0] = vertex.uv[1] = 0.0f;
            vertex.outline[0] = triangle.normal.x;
            vertex.outline[1] = triangle.normal.y;
            vertex.outline[2] = triangle.normal.z;
            scene.vertices.push_back(vertex);
        }
    }
    double radius = 0.5;
    for (const auto& v : scene.vertices) {
        const double dx = v.position[0], dy = v.position[1] - 0.5, dz = v.position[2];
        radius = std::max(radius, std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    scene.radius = static_cast<float>(radius);
    return scene;
}

} // namespace

PreviewScene preview_mesh(const std::filesystem::path& source, const std::string& bytes) {
    const auto format = source_format(source);
    if (const auto* issue = model_loader_issue(format)) throw std::runtime_error(issue);
    if (format == SourceFormat::Glb) {
        // Direct GLB read: keeps everything the cel shading needs. Pictor
        // remains the fallback for GLBs this reader cannot handle.
        try {
            PreviewScene scene = load_glb_preview(bytes);
            scene.face_preset =
                face_preset_for_hint(source.filename().string().c_str());
            return scene;
        } catch (const std::exception&) {
            // fall through to Pictor
        }
    }
    return normalize(format == SourceFormat::Fbx
        ? fbx_triangles(bytes) : triangles(load_static_model(source, bytes)));
}

} // namespace ergo::studio::plugins::asset_import
