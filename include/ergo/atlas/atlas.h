#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ergo::atlas {

enum class Semantic : std::uint8_t { BaseColor, Emission, MetallicRoughness, Normal };
enum class Wrap : std::uint8_t { Clamp, Repeat, Mirror };
enum class Alpha : std::uint8_t { Opaque, Mask, Blend };
using Pixel = std::array<std::uint8_t, 4>;
using Color = std::array<float, 4>;

struct Texture {
    std::string id;
    Semantic semantic = Semantic::BaseColor;
    Wrap wrap_u = Wrap::Clamp;
    Wrap wrap_v = Wrap::Clamp;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<Pixel> pixels;
};

struct Material {
    std::string id;
    // BaseColor, Emission, MetallicRoughness, Normal; empty means absent.
    std::array<std::string, 4> textures;
    Color base_color{1, 1, 1, 1};
    std::array<float, 3> emission{0, 0, 0};
    float metallic = 0;
    float roughness = 1;
    float alpha_cutoff = 0.5f;
    Alpha alpha = Alpha::Opaque;
    bool double_sided = false;
    bool independent = false;  // independent ornament, ordered/coplanar surface, etc.
    std::string pipeline;
};

struct Vertex {
    std::array<float, 3> position{};
    std::array<float, 3> normal{0, 0, 1};
    std::array<float, 2> uv{};
    Color color{1, 1, 1, 1};
};

struct Primitive {
    std::string id;
    std::string material;
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

struct Asset {
    std::string id;
    std::string partition;
    // Positions and normals are already transformed to the partition coordinate system.
    std::vector<Primitive> primitives;
};

struct Input {
    std::vector<Texture> textures;
    std::vector<Material> materials;
    std::vector<Asset> assets;
};

struct Options {
    std::uint32_t max_page_edge = 1024;
    std::uint32_t padding = 2;
    std::uint32_t max_pages = 64;
    std::uint64_t max_page_texels = 64u * 1024u * 1024u;
};

struct Tile {
    std::uint32_t page = 0;
    std::uint32_t x = 0;
    std::uint32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct Page {
    Semantic semantic = Semantic::BaseColor;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // RGBA8, row-major, top-origin. Only BaseColor and Emission RGB are sRGB.
    std::vector<Pixel> pixels;
};

struct Binding {
    std::string id;
    Semantic semantic = Semantic::BaseColor;
    Wrap wrap_u = Wrap::Clamp;
    Wrap wrap_v = Wrap::Clamp;
    // Independently filtered and padded tiles, level zero first. Normalized
    // source UVs are wrapped before remapping to each tile. Sample page L0 only.
    std::vector<Tile> levels;
};

struct MaterialEntry {
    Material source;
    // Index into bindings; -1 means absent. Scalars are exact, not texture-mipped.
    std::array<std::int32_t, 4> bindings{-1, -1, -1, -1};
};

struct BatchVertex {
    Vertex source;
    std::uint32_t material = 0;
    std::uint32_t asset = 0;
};

struct Range {
    std::string primitive;
    std::uint32_t asset = 0;
    std::uint32_t material = 0;
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
};

struct Bounds {
    std::array<float, 3> min{};
    std::array<float, 3> max{};
};

struct Batch {
    std::string partition;
    std::string pipeline;
    Alpha alpha = Alpha::Opaque;
    bool double_sided = false;
    // Nonempty for ordered/independent parts and all Blend primitives.
    std::string independent_asset;
    std::string independent_primitive;
    Bounds bounds;
    std::vector<BatchVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Range> ranges;
};

struct Output {
    std::vector<Page> pages;
    std::vector<Binding> bindings;
    std::vector<MaterialEntry> materials;
    std::vector<std::string> assets;
    std::vector<Batch> batches;
    std::uint64_t input_triangles = 0;
    std::uint64_t output_triangles = 0;
    std::uint64_t input_vertices = 0;
    std::uint64_t output_vertices = 0;
    std::uint64_t unique_textures = 0;
    std::uint64_t page_bytes = 0;
};

enum class Error : std::uint8_t {
    None, InvalidOptions, DuplicateId, InvalidTexture, InvalidMaterial,
    InvalidGeometry, MissingReference, CapacityExceeded
};

struct Result {
    Error error = Error::None;
    std::string detail;
    Output output;
    explicit operator bool() const noexcept { return error == Error::None; }
};

// Pure offline CPU build. Input is not modified; failed results have no output.
Result build(const Input& input, const Options& options = {});

// Reference bilinear sampler. Explicit source mip; RGB returned in linear
// space, alpha linear. Source UVs can repeat or mirror across the tile.
bool sample(const Output& output, std::size_t binding, std::size_t level,
            float u, float v, Color& color);

} // namespace ergo::atlas
