#include "atlas_detail.h"

#include <algorithm>
#include <limits>
#include <map>
#include <tuple>

namespace ergo::atlas::detail {
namespace {

using Key = std::tuple<std::string, std::string, Alpha, bool, std::string, std::string>;

template <typename T>
std::vector<const T*> by_id(const std::vector<T>& input) {
    std::vector<const T*> sorted;
    sorted.reserve(input.size());
    for (const auto& item : input) sorted.push_back(&item);
    std::sort(sorted.begin(), sorted.end(), [](const T* a, const T* b) { return a->id < b->id; });
    return sorted;
}

Batch new_batch(const Key& key) {
    Batch batch;
    std::tie(batch.partition, batch.pipeline, batch.alpha, batch.double_sided,
             batch.independent_asset, batch.independent_primitive) = key;
    return batch;
}

Result append(Batch& batch, const Primitive& primitive, std::uint32_t asset, std::uint32_t material) {
    const auto limit = std::numeric_limits<std::uint32_t>::max();
    if (primitive.vertices.size() > limit - batch.vertices.size() ||
        primitive.indices.size() > limit - batch.indices.size())
        return failure(Error::CapacityExceeded, "batch indices: " + primitive.id);

    const auto first_vertex = static_cast<std::uint32_t>(batch.vertices.size());
    const auto first_index = static_cast<std::uint32_t>(batch.indices.size());
    for (const auto& vertex : primitive.vertices) {
        if (batch.vertices.empty()) batch.bounds = {vertex.position, vertex.position};
        for (std::size_t axis = 0; axis < vertex.position.size(); ++axis) {
            batch.bounds.min[axis] = std::min(batch.bounds.min[axis], vertex.position[axis]);
            batch.bounds.max[axis] = std::max(batch.bounds.max[axis], vertex.position[axis]);
        }
        batch.vertices.push_back({vertex, material, asset});
    }
    for (auto index : primitive.indices) batch.indices.push_back(first_vertex + index);
    batch.ranges.push_back({primitive.id, asset, material, first_vertex,
                            static_cast<std::uint32_t>(primitive.vertices.size()), first_index,
                            static_cast<std::uint32_t>(primitive.indices.size())});
    return {};
}

} // namespace

Result make_batches(const Input& input, Output& output) {
    std::map<std::string, std::int32_t> binding_indices;
    for (std::size_t i = 0; i < output.bindings.size(); ++i)
        binding_indices.emplace(output.bindings[i].id, static_cast<std::int32_t>(i));

    std::map<std::string, std::uint32_t> material_indices;
    for (const auto* material : by_id(input.materials)) {
        MaterialEntry entry;
        entry.source = *material;
        for (std::size_t i = 0; i < material->textures.size(); ++i) {
            if (!material->textures[i].empty()) entry.bindings[i] = binding_indices.at(material->textures[i]);
        }
        material_indices.emplace(material->id, static_cast<std::uint32_t>(output.materials.size()));
        output.materials.push_back(std::move(entry));
    }

    std::map<Key, Batch> batches;
    for (const auto* asset : by_id(input.assets)) {
        const auto index = static_cast<std::uint32_t>(output.assets.size());
        output.assets.push_back(asset->id);
        for (const auto* part : by_id(asset->primitives)) {
            const auto material_index = material_indices.at(part->material);
            const auto& material = output.materials[material_index].source;
            const bool independent = material.independent || material.alpha == Alpha::Blend;
            const Key key{asset->partition, material.pipeline, material.alpha, material.double_sided,
                          independent ? asset->id : std::string{}, independent ? part->id : std::string{}};
            auto it = batches.find(key);
            if (it == batches.end()) it = batches.emplace(key, new_batch(key)).first;
            auto result = append(it->second, *part, index, material_index);
            if (!result) return result;
            output.input_triangles += part->indices.size() / 3;
            output.input_vertices += part->vertices.size();
        }
    }

    for (auto& pair : batches) {
        auto& batch = pair.second;
        output.output_triangles += batch.indices.size() / 3;
        output.output_vertices += batch.vertices.size();
        output.batches.push_back(std::move(batch));
    }
    return {};
}

} // namespace ergo::atlas::detail
