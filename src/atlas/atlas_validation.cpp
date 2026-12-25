#include "atlas_detail.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace ergo::atlas::detail {
namespace {

template <std::size_t N>
bool finite(const std::array<float, N>& value) {
    return std::all_of(value.begin(), value.end(), [](float x) { return std::isfinite(x); });
}

bool unit(float value) {
    return std::isfinite(value) && value >= 0 && value <= 1;
}

bool valid_wrap(Wrap wrap) {
    return wrap == Wrap::Clamp || wrap == Wrap::Repeat || wrap == Wrap::Mirror;
}

bool valid_alpha(Alpha alpha) {
    return alpha == Alpha::Opaque || alpha == Alpha::Mask || alpha == Alpha::Blend;
}

} // namespace

Result validate(const Input& input, const Options& options) {
    if (options.max_page_edge < 4 || options.max_page_edge > 16384 ||
        options.padding == 0 || options.padding > options.max_page_edge / 4 ||
        options.max_pages == 0 || options.max_page_texels == 0)
        return failure(Error::InvalidOptions, "invalid atlas size, padding or budget");

    if (input.textures.size() > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max()) ||
        input.materials.size() > std::numeric_limits<std::uint32_t>::max() ||
        input.assets.size() > std::numeric_limits<std::uint32_t>::max())
        return failure(Error::CapacityExceeded, "too many input records");

    std::map<std::string, Semantic> textures;
    for (const auto& texture : input.textures) {
        if (texture.id.empty() || !textures.emplace(texture.id, texture.semantic).second)
            return failure(Error::DuplicateId, "texture: " + texture.id);
        if (texture.semantic > Semantic::Normal || !valid_wrap(texture.wrap_u) ||
            !valid_wrap(texture.wrap_v) || !texture.width || !texture.height ||
            texture.width > options.max_page_edge - 2 * options.padding ||
            texture.height > options.max_page_edge - 2 * options.padding ||
            static_cast<std::uint64_t>(texture.width) * texture.height != texture.pixels.size())
            return failure(Error::InvalidTexture, "texture: " + texture.id);
    }

    std::set<std::string> materials;
    for (const auto& material : input.materials) {
        if (material.id.empty() || !materials.insert(material.id).second)
            return failure(Error::DuplicateId, "material: " + material.id);
        if (!valid_alpha(material.alpha) || !unit(material.metallic) || !unit(material.roughness) ||
            !unit(material.alpha_cutoff) ||
            !std::all_of(material.base_color.begin(), material.base_color.end(), unit) ||
            !finite(material.emission) ||
            std::any_of(material.emission.begin(), material.emission.end(), [](float v) { return v < 0; }))
            return failure(Error::InvalidMaterial, "material: " + material.id);
        for (std::size_t i = 0; i < material.textures.size(); ++i) {
            const auto& id = material.textures[i];
            if (id.empty()) continue;
            const auto it = textures.find(id);
            if (it == textures.end()) return failure(Error::MissingReference, "texture: " + id);
            if (it->second != static_cast<Semantic>(i))
                return failure(Error::InvalidMaterial, "texture semantic: " + id);
        }
    }

    std::set<std::string> assets;
    for (const auto& asset : input.assets) {
        if (asset.id.empty() || !assets.insert(asset.id).second)
            return failure(Error::DuplicateId, "asset: " + asset.id);
        std::set<std::string> parts;
        for (const auto& primitive : asset.primitives) {
            if (primitive.id.empty() || !parts.insert(primitive.id).second)
                return failure(Error::DuplicateId, "primitive: " + asset.id + "/" + primitive.id);
            if (!materials.count(primitive.material))
                return failure(Error::MissingReference, "material: " + primitive.material);
            if (primitive.indices.empty() || primitive.indices.size() % 3 != 0 ||
                primitive.vertices.empty() ||
                primitive.indices.size() > std::numeric_limits<std::uint32_t>::max() ||
                primitive.vertices.size() > std::numeric_limits<std::uint32_t>::max())
                return failure(Error::InvalidGeometry, "primitive: " + primitive.id);
            for (auto index : primitive.indices) {
                if (index >= primitive.vertices.size())
                    return failure(Error::InvalidGeometry, "index: " + primitive.id);
            }
            for (const auto& vertex : primitive.vertices) {
                if (!finite(vertex.position) || !finite(vertex.normal) || !finite(vertex.uv) ||
                    !std::all_of(vertex.color.begin(), vertex.color.end(), unit))
                    return failure(Error::InvalidGeometry, "vertex: " + primitive.id);
            }
        }
    }
    return {};
}

} // namespace ergo::atlas::detail
