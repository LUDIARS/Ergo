// GLB preview loader + cel-shading mirror (tools/studio/plugins/asset_import/
// glb_preview.h, preview_shading.h). Pure CPU: these run without
// Pictor/Vulkan, unlike the asset-import tests. The GLBs are assembled here
// (JSON + BIN chunk) so no model assets live in the repo.
#include "plugins/asset_import/glb_preview.h"
#include "plugins/asset_import/preview_shading.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

namespace ergo::studio::plugins::asset_import {
namespace {

// Assembles a GLB from a JSON body plus binary blobs. The body carries
// @VIEWS@ / @ACCESSORS@ / @BINLEN@ placeholders filled from the blobs added.
struct TestGlb {
    std::string bin;
    std::vector<std::string> views;
    std::vector<std::string> accessors;

    int add_view(const void* data, size_t size, int stride = 0) {
        while (bin.size() % 4) bin.push_back('\0');
        const size_t offset = bin.size();
        bin.append(static_cast<const char*>(data), size);
        std::string view = "{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) +
                           ",\"byteLength\":" + std::to_string(size);
        if (stride) view += ",\"byteStride\":" + std::to_string(stride);
        view += "}";
        views.push_back(view);
        return static_cast<int>(views.size()) - 1;
    }
    template <typename T>
    int add_view(std::initializer_list<T> values, int stride = 0) {
        return add_view(values.begin(), values.size() * sizeof(T), stride);
    }
    int add_accessor(int view, int byte_offset, int component_type, const char* type, int count,
                     bool normalized = false) {
        std::string accessor = "{\"bufferView\":" + std::to_string(view) +
                               ",\"byteOffset\":" + std::to_string(byte_offset) +
                               ",\"componentType\":" + std::to_string(component_type) +
                               ",\"type\":\"" + type + "\",\"count\":" + std::to_string(count);
        if (normalized) accessor += ",\"normalized\":true";
        accessor += "}";
        accessors.push_back(accessor);
        return static_cast<int>(accessors.size()) - 1;
    }
    std::string finish(std::string json) const {
        auto replace = [&](const char* token, const std::string& value) {
            const size_t pos = json.find(token);
            if (pos != std::string::npos) json.replace(pos, std::strlen(token), value);
        };
        auto join = [](const std::vector<std::string>& parts) {
            std::string out;
            for (size_t i = 0; i < parts.size(); ++i) out += (i ? "," : "") + parts[i];
            return out;
        };
        replace("@VIEWS@", join(views));
        replace("@ACCESSORS@", join(accessors));
        replace("@BINLEN@", std::to_string(bin.size()));
        while (json.size() % 4) json.push_back(' ');
        std::string padded_bin = bin;
        while (padded_bin.size() % 4) padded_bin.push_back('\0');
        std::string glb;
        auto put32 = [&](uint32_t v) {
            for (int i = 0; i < 4; ++i) glb.push_back(static_cast<char>((v >> (8 * i)) & 0xff));
        };
        put32(0x46546C67);  // glTF
        put32(2);
        put32(static_cast<uint32_t>(12 + 8 + json.size() + 8 + padded_bin.size()));
        put32(static_cast<uint32_t>(json.size()));
        put32(0x4E4F534A);  // JSON
        glb += json;
        put32(static_cast<uint32_t>(padded_bin.size()));
        put32(0x004E4942);  // BIN
        glb += padded_bin;
        return glb;
    }
};

void expect_vec3(const float v[3], float x, float y, float z) {
    EXPECT_NEAR(v[0], x, 1e-5f);
    EXPECT_NEAR(v[1], y, 1e-5f);
    EXPECT_NEAR(v[2], z, 1e-5f);
}

// One opaque indexed primitive with full attributes + extras material, and
// one transparent non-indexed interleaved primitive without extras, listed
// transparent-first so draw reordering is observable.
TEST(GlbPreview, NormalizationMaterialsAndDrawOrder) {
    TestGlb glb;
    const int pos_a = glb.add_accessor(
        glb.add_view<float>({0, 0, 0, 2, 0, 0, 0, 4, 0}), 0, 5126, "VEC3", 3);
    const int nrm_a = glb.add_accessor(
        glb.add_view<float>({0, 0, 1, 0, 0, 1, 0, 0, 1}), 0, 5126, "VEC3", 3);
    const int col_a = glb.add_accessor(
        glb.add_view<uint8_t>({255, 128, 0, 255, 0, 255, 0, 128, 0, 0, 255, 255}),
        0, 5121, "VEC4", 3, true);
    const int uv_a =
        glb.add_accessor(glb.add_view<float>({0, 0, 1, 0, 0, 1}), 0, 5126, "VEC2", 3);
    const int out_a = glb.add_accessor(
        glb.add_view<int8_t>({127, 0, 0, 0, 127, 0, 0, 0, 127, 0, 0, 0}),
        0, 5120, "VEC4", 3, true);
    const int idx_a =
        glb.add_accessor(glb.add_view<uint16_t>({0, 1, 2}), 0, 5123, "SCALAR", 3);
    // Interleaved position+normal, stride 24, no colour/uv/outline.
    const int interleaved = glb.add_view<float>(
        {0, 0, 1, 0, 1, 0, 2, 0, 1, 0, 1, 0, 0, 4, 1, 0, 1, 0}, 24);
    const int pos_b = glb.add_accessor(interleaved, 0, 5126, "VEC3", 3);
    const int nrm_b = glb.add_accessor(interleaved, 12, 5126, "VEC3", 3);

    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
        "\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0,\"translation\":[10,1,-1]}],"
        "\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":" + std::to_string(pos_b) +
        ",\"NORMAL\":" + std::to_string(nrm_b) + "},\"material\":1},"
        "{\"attributes\":{\"POSITION\":" + std::to_string(pos_a) +
        ",\"NORMAL\":" + std::to_string(nrm_a) +
        ",\"COLOR_0\":" + std::to_string(col_a) +
        ",\"TEXCOORD_0\":" + std::to_string(uv_a) +
        ",\"_OUTLINE\":" + std::to_string(out_a) +
        "},\"indices\":" + std::to_string(idx_a) + ",\"material\":0}]}],"
        "\"materials\":["
        "{\"name\":\"glasses\",\"extras\":{\"base\":\"#FF8000\",\"shade\":\"#808080\",\"line\":\"#00FF00\","
        "\"bias\":0.3,\"rim\":0.5,\"lw\":0.8}},"
        "{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.5,0.25,0.125,0.5]},"
        "\"alphaMode\":\"BLEND\"}],"
        "\"accessors\":[@ACCESSORS@],\"bufferViews\":[@VIEWS@],"
        "\"buffers\":[{\"byteLength\":@BINLEN@}]}";
    const PreviewScene scene = load_glb_preview(glb.finish(json));

    ASSERT_EQ(scene.vertices.size(), 6u);
    ASSERT_EQ(scene.draws.size(), 2u);
    // Opaque (material 0) first even though the mesh lists it second.
    EXPECT_EQ(scene.draws[0].material, 0);
    EXPECT_EQ(scene.draws[0].first, 0u);
    EXPECT_EQ(scene.draws[0].count, 3u);
    EXPECT_EQ(scene.draws[1].material, 1);
    EXPECT_EQ(scene.draws[1].first, 3u);
    EXPECT_NEAR(scene.model_height, 4.0f, 1e-5f);
    EXPECT_NEAR(scene.radius, std::sqrt(0.328125f), 1e-5f);

    // Bounds x 10..12, y 1..5, z -1..0 -> XZ centred, feet 0, head 1.
    expect_vec3(scene.vertices[0].position, -0.25f, 0.0f, -0.125f);
    expect_vec3(scene.vertices[1].position, 0.25f, 0.0f, -0.125f);
    expect_vec3(scene.vertices[2].position, -0.25f, 1.0f, -0.125f);
    expect_vec3(scene.vertices[3].position, -0.25f, 0.0f, 0.125f);

    // Attributes survive; missing ones default (white, uv 0, outline=normal).
    EXPECT_NEAR(scene.vertices[0].color[0], 1.0f, 1e-5f);
    EXPECT_NEAR(scene.vertices[0].color[1], 128.0f / 255.0f, 1e-5f);
    EXPECT_NEAR(scene.vertices[1].color[3], 128.0f / 255.0f, 1e-5f);
    EXPECT_NEAR(scene.vertices[1].uv[0], 1.0f, 1e-5f);
    expect_vec3(scene.vertices[0].normal, 0, 0, 1);
    expect_vec3(scene.vertices[0].outline, 1, 0, 0);
    EXPECT_NEAR(scene.vertices[3].color[0], 1.0f, 1e-5f);
    EXPECT_NEAR(scene.vertices[3].color[3], 1.0f, 1e-5f);
    EXPECT_NEAR(scene.vertices[3].uv[0], 0.0f, 1e-5f);
    expect_vec3(scene.vertices[3].outline, 0, 1, 0);

    ASSERT_EQ(scene.materials.size(), 2u);
    const PreviewMaterial& extras = scene.materials[0];
    // #FF8000 / #808080 converted sRGB -> linear (Three.js hex colours).
    expect_vec3(extras.base, 1.0f, 0.21586f, 0.0f);
    expect_vec3(extras.shade, 0.21586f, 0.21586f, 0.21586f);
    expect_vec3(extras.line, 0.0f, 1.0f, 0.0f);
    EXPECT_TRUE(extras.has_line);
    EXPECT_FALSE(extras.flat);
    EXPECT_FALSE(extras.crystal);
    EXPECT_FALSE(extras.transparent);
    EXPECT_NEAR(extras.bias, 0.3f, 1e-5f);
    EXPECT_NEAR(extras.rim, 0.5f, 1e-5f);
    EXPECT_NEAR(extras.line_width, 0.8f, 1e-5f);
    EXPECT_NEAR(extras.alpha, 1.0f, 1e-5f);
    EXPECT_EQ(extras.texture, -1);
    // Glasses material by name; pivot from its normalized bounds
    // (x -0.25..0.25, y 0..1, z all -0.125).
    EXPECT_TRUE(extras.glasses);
    EXPECT_TRUE(scene.has_glasses);
    expect_vec3(scene.glasses_pivot, 0.0f, 0.5f, -0.125f);

    const PreviewMaterial& plain = scene.materials[1];
    expect_vec3(plain.base, 0.5f, 0.25f, 0.125f);   // baseColorFactor as-is
    expect_vec3(plain.shade, 0.5f, 0.25f, 0.125f);  // shade defaults to base
    EXPECT_FALSE(plain.has_line);
    EXPECT_TRUE(plain.transparent);  // alpha 0.5 + BLEND
    EXPECT_NEAR(plain.alpha, 0.5f, 1e-5f);
    EXPECT_TRUE(scene.textures.empty());
}

// Rest-pose skinning: joint 1 is rotated 90 degrees about Z and translated,
// so its vertex moves and its normal rotates; joint 0 is identity.
TEST(GlbPreview, SkinningRestPose) {
    TestGlb glb;
    const int pos = glb.add_accessor(
        glb.add_view<float>({0, 0, 0, 1, 0, 0, 0, 2, 0}), 0, 5126, "VEC3", 3);
    const int nrm = glb.add_accessor(
        glb.add_view<float>({1, 0, 0, 1, 0, 0, 1, 0, 0}), 0, 5126, "VEC3", 3);
    const int joints = glb.add_accessor(
        glb.add_view<uint8_t>({0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0}), 0, 5121, "VEC4", 3);
    const int weights = glb.add_accessor(
        glb.add_view<uint16_t>({65535, 0, 0, 0, 65535, 0, 0, 0, 65535, 0, 0, 0}),
        0, 5123, "VEC4", 3, true);
    const int idx = glb.add_accessor(glb.add_view<uint32_t>({0, 1, 2}), 0, 5125, "SCALAR", 3);
    const int ibm = glb.add_accessor(
        glb.add_view<float>({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
                             1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}),
        0, 5126, "MAT4", 2);

    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
        "\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"children\":[1,2,3]},{\"mesh\":0,\"skin\":0},{},"
        "{\"translation\":[2,0,0],\"rotation\":[0,0,0.70710678,0.70710678]}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":" +
        std::to_string(pos) + ",\"NORMAL\":" + std::to_string(nrm) +
        ",\"JOINTS_0\":" + std::to_string(joints) +
        ",\"WEIGHTS_0\":" + std::to_string(weights) +
        "},\"indices\":" + std::to_string(idx) + "}]}],"
        "\"skins\":[{\"joints\":[2,3],\"inverseBindMatrices\":" + std::to_string(ibm) + "}],"
        "\"accessors\":[@ACCESSORS@],\"bufferViews\":[@VIEWS@],"
        "\"buffers\":[{\"byteLength\":@BINLEN@}]}";
    const PreviewScene scene = load_glb_preview(glb.finish(json));

    ASSERT_EQ(scene.vertices.size(), 3u);
    // B: (1,0,0) -> Rz90 -> (0,1,0) -> +(2,0,0). Bounds x 0..2, y 0..2.
    expect_vec3(scene.vertices[0].position, -0.5f, 0.0f, 0.0f);
    expect_vec3(scene.vertices[1].position, 0.5f, 0.5f, 0.0f);
    expect_vec3(scene.vertices[2].position, -0.5f, 1.0f, 0.0f);
    expect_vec3(scene.vertices[0].normal, 1, 0, 0);
    expect_vec3(scene.vertices[1].normal, 0, 1, 0);   // rotated with the joint
    expect_vec3(scene.vertices[1].outline, 0, 1, 0);  // outline follows normal
    EXPECT_NEAR(scene.model_height, 2.0f, 1e-5f);
    // No material on the primitive: one default material is supplied.
    ASSERT_EQ(scene.materials.size(), 1u);
    EXPECT_EQ(scene.draws[0].material, 0);
    expect_vec3(scene.materials[0].base, 1, 1, 1);
}

// PNG chunk with a correct CRC (the loader ignores CRCs; keep the fixture
// honest anyway).
std::string png_chunk(const char* type, const std::string& data) {
    std::string out;
    const uint32_t length = static_cast<uint32_t>(data.size());
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<char>((length >> (8 * i)) & 0xff));
    out += type;
    out += data;
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 4; i < out.size(); ++i) {
        crc ^= static_cast<uint8_t>(out[i]);
        for (int k = 0; k < 8; ++k) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    crc ^= 0xFFFFFFFFu;
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<char>((crc >> (8 * i)) & 0xff));
    return out;
}

std::string make_png(int width, int height, int color_type, const std::string& idat) {
    std::string png("\x89PNG\r\n\x1a\n", 8);
    std::string ihdr;
    for (int i = 3; i >= 0; --i) ihdr.push_back(static_cast<char>((width >> (8 * i)) & 0xff));
    for (int i = 3; i >= 0; --i) ihdr.push_back(static_cast<char>((height >> (8 * i)) & 0xff));
    ihdr.push_back(8);  // bit depth
    ihdr.push_back(static_cast<char>(color_type));
    ihdr += std::string(3, '\0');  // compression, filter, interlace
    png += png_chunk("IHDR", ihdr);
    png += png_chunk("IDAT", idat);
    png += png_chunk("IEND", "");
    return png;
}

// zlib stream wrapping raw scanlines in a stored (uncompressed) block.
std::string zlib_stored(const std::string& raw) {
    std::string out;
    out.push_back(static_cast<char>(0x78));
    out.push_back(static_cast<char>(0x01));
    out.push_back(1);  // BFINAL=1, BTYPE=00, then padding to byte boundary
    const uint16_t length = static_cast<uint16_t>(raw.size());
    out.push_back(static_cast<char>(length & 0xff));
    out.push_back(static_cast<char>(length >> 8));
    out.push_back(static_cast<char>(~length & 0xff));
    out.push_back(static_cast<char>((~length >> 8) & 0xff));
    out += raw;
    uint32_t a = 1, b = 0;
    for (const char c : raw) {
        a = (a + static_cast<uint8_t>(c)) % 65521;
        b = (b + a) % 65521;
    }
    const uint32_t adler = (b << 16) | a;
    for (int i = 3; i >= 0; --i) out.push_back(static_cast<char>((adler >> (8 * i)) & 0xff));
    return out;
}

TEST(GlbPreview, PngTextureDecodesAndJpegFallsBack) {
    // 2x2 RGBA. Row 0 filter None, row 1 filter Up (stored as deltas).
    const std::string raw = std::string("\x00\xff\x00\x00\xff\x00\xff\x00\x80", 9) +
                            std::string("\x02\x01\x00\xff\x00\x0a\x15\x1e\xa8", 9);
    const std::string png = make_png(2, 2, 6, zlib_stored(raw));
    const std::string jpeg = "\xff\xd8\xff\xe0not really a jpeg";

    TestGlb glb;
    const int pos = glb.add_accessor(
        glb.add_view<float>({0, 0, 0, 1, 0, 0, 0, 1, 0}), 0, 5126, "VEC3", 3);
    const int png_view = glb.add_view(png.data(), png.size());
    const int jpeg_view = glb.add_view(jpeg.data(), jpeg.size());

    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,"
        "\"scenes\":[{\"nodes\":[0]}],\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":" + std::to_string(pos) + "},\"material\":0},"
        "{\"attributes\":{\"POSITION\":" + std::to_string(pos) + "},\"material\":1}]}],"
        "\"materials\":["
        "{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}},"
        "\"extras\":{\"tex\":\"face\",\"base\":\"#FFFFFF\"}},"
        "{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":1}}}],"
        "\"textures\":[{\"source\":0},{\"source\":1}],"
        "\"images\":[{\"mimeType\":\"image/png\",\"bufferView\":" + std::to_string(png_view) +
        "},{\"mimeType\":\"image/jpeg\",\"bufferView\":" + std::to_string(jpeg_view) + "}],"
        "\"accessors\":[@ACCESSORS@],\"bufferViews\":[@VIEWS@],"
        "\"buffers\":[{\"byteLength\":@BINLEN@}]}";
    const PreviewScene scene = load_glb_preview(glb.finish(json));

    ASSERT_EQ(scene.textures.size(), 1u);
    const PreviewTexture& texture = scene.textures[0];
    EXPECT_EQ(texture.width, 2);
    EXPECT_EQ(texture.height, 2);
    const std::vector<uint8_t> expected = {255, 0, 0, 255, 0, 255, 0, 128,
                                           0, 0, 255, 255, 10, 20, 30, 40};
    EXPECT_EQ(texture.rgba, expected);
    EXPECT_EQ(scene.materials[0].texture, 0);
    EXPECT_EQ(scene.materials[1].texture, -1);  // JPEG: base colour fallback
}

TEST(GlbPreview, DynamicHuffmanPngDecodes) {
    // 21x3 RGB, filter None rows; IDAT is a dynamic-Huffman zlib stream
    // (generated once with zlib level 9) over the scanlines checked below.
    static constexpr uint8_t kIdat[] = {
        120, 218, 45, 78, 137, 17, 192, 32, 8, 99, 85, 242, 236, 191, 66, 19,
        172, 231, 97, 128, 60, 14, 176, 203, 20, 128, 203, 205, 201, 227, 2, 175,
        58, 67, 138, 202, 96, 87, 107, 88, 215, 22, 101, 50, 85, 196, 2, 45,
        140, 136, 245, 97, 116, 191, 230, 44, 149, 118, 85, 104, 10, 190, 36, 149,
        137, 129, 228, 164, 7, 102, 115, 177, 185, 253, 206, 195, 20, 89, 97, 50,
        235, 121, 33, 143, 225, 206, 240, 1, 47, 155, 72, 123};
    const std::string png = make_png(
        21, 3, 2, std::string(reinterpret_cast<const char*>(kIdat), sizeof(kIdat)));

    TestGlb glb;
    const int pos = glb.add_accessor(
        glb.add_view<float>({0, 0, 0, 1, 0, 0, 0, 1, 0}), 0, 5126, "VEC3", 3);
    const int png_view = glb.add_view(png.data(), png.size());
    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":" +
        std::to_string(pos) + "},\"material\":0}]}],"
        "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0}}}],"
        "\"textures\":[{\"source\":0}],"
        "\"images\":[{\"mimeType\":\"image/png\",\"bufferView\":" + std::to_string(png_view) +
        "}],\"accessors\":[@ACCESSORS@],\"bufferViews\":[@VIEWS@],"
        "\"buffers\":[{\"byteLength\":@BINLEN@}]}";
    const PreviewScene scene = load_glb_preview(glb.finish(json));

    ASSERT_EQ(scene.textures.size(), 1u);
    const PreviewTexture& texture = scene.textures[0];
    EXPECT_EQ(texture.width, 21);
    EXPECT_EQ(texture.height, 3);
    ASSERT_EQ(texture.rgba.size(), 21u * 3u * 4u);
    // First scanline starts 98,98,97 / 97,99,98 ...; alpha filled with 255.
    EXPECT_EQ(texture.rgba[0], 98);
    EXPECT_EQ(texture.rgba[1], 98);
    EXPECT_EQ(texture.rgba[2], 97);
    EXPECT_EQ(texture.rgba[3], 255);
    EXPECT_EQ(texture.rgba[4], 97);
    // Last pixel of the last row: 97,99,98.
    const size_t last = texture.rgba.size() - 4;
    EXPECT_EQ(texture.rgba[last], 97);
    EXPECT_EQ(texture.rgba[last + 1], 99);
    EXPECT_EQ(texture.rgba[last + 2], 98);
}

// mini-gtest has no EXPECT_THROW.
bool load_throws(const std::string& bytes) {
    try {
        load_glb_preview(bytes);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

TEST(GlbPreview, RejectsMalformedInput) {
    EXPECT_TRUE(load_throws(""));
    EXPECT_TRUE(load_throws("not a glb at all........"));

    TestGlb glb;
    const int pos = glb.add_accessor(
        glb.add_view<float>({0, 0, 0, 1, 0, 0, 0, 1, 0}), 0, 5126, "VEC3", 3);
    const std::string json =
        "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":" +
        std::to_string(pos) +
        "}}]}],\"accessors\":[@ACCESSORS@],\"bufferViews\":[@VIEWS@],"
        "\"buffers\":[{\"byteLength\":@BINLEN@}]}";
    const std::string good = glb.finish(json);
    EXPECT_FALSE(load_throws(good));
    // Truncated inside the BIN chunk.
    EXPECT_TRUE(load_throws(good.substr(0, good.size() - 4)));

    // Accessor count overrunning its bufferView.
    TestGlb bad;
    const int bad_pos = bad.add_accessor(
        bad.add_view<float>({0, 0, 0}), 0, 5126, "VEC3", 100);
    const std::string bad_json =
        "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],"
        "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":" +
        std::to_string(bad_pos) +
        "}}]}],\"accessors\":[@ACCESSORS@],\"bufferViews\":[@VIEWS@],"
        "\"buffers\":[{\"byteLength\":@BINLEN@}]}";
    EXPECT_TRUE(load_throws(bad.finish(bad_json)));

    // Valid container, no geometry at all.
    TestGlb empty;
    EXPECT_TRUE(load_throws(empty.finish(
        "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[]}],"
        "\"nodes\":[],\"accessors\":[],\"bufferViews\":[],"
        "\"buffers\":[{\"byteLength\":0}]}")));
}

// ---- shading mirror -----------------------------------------------------------

PreviewMaterial cel_material() {
    PreviewMaterial material;
    material.base[0] = 0.8f;
    material.base[1] = 0.4f;
    material.base[2] = 0.2f;
    material.shade[0] = 0.4f;
    material.shade[1] = 0.2f;
    material.shade[2] = 0.1f;  // tint = 0.5 per channel
    return material;
}

ShadeInput shade_input(float nx, float ny, float nz) {
    ShadeInput input;
    input.normal[0] = nx;
    input.normal[1] = ny;
    input.normal[2] = nz;
    return input;  // view (0,0,1), colour white, front facing
}

void expect_rgb(const std::array<float, 3>& rgb, float r, float g, float b) {
    EXPECT_NEAR(rgb[0], r, 1e-5f);
    EXPECT_NEAR(rgb[1], g, 1e-5f);
    EXPECT_NEAR(rgb[2], b, 1e-5f);
}

TEST(PreviewShading, CelBoundary) {
    const PreviewMaterial material = cel_material();
    const float light[3] = {0, 0, 1};
    // Facing the light: lit side is the base colour.
    expect_rgb(shade_preview_pixel(material, shade_input(0, 0, 1), light), 0.8f, 0.4f, 0.2f);
    // Facing away: base * (shade/base) = shade.
    expect_rgb(shade_preview_pixel(material, shade_input(0, 0, -1), light), 0.4f, 0.2f, 0.1f);
    // Perpendicular: d=0.5, the +0.09 lift puts it on the lit side...
    expect_rgb(shade_preview_pixel(material, shade_input(1, 0, 0), light), 0.8f, 0.4f, 0.2f);
    // ...unless vertex alpha (painted shadow) drags it into shade.
    ShadeInput painted = shade_input(1, 0, 0);
    painted.color[3] = 0.0f;
    expect_rgb(shade_preview_pixel(material, painted, light), 0.4f, 0.2f, 0.1f);
    // Back faces flip the normal (double-sided materials).
    ShadeInput back = shade_input(0, 0, -1);
    back.front_facing = false;
    expect_rgb(shade_preview_pixel(material, back, light), 0.8f, 0.4f, 0.2f);
}

TEST(PreviewShading, BiasShiftsBoundary) {
    PreviewMaterial material = cel_material();
    const float light[3] = {0, 0, 1};
    // dot(N,L) = -0.1 -> d = 0.45; +0.09 lift alone keeps it lit.
    const ShadeInput input = shade_input(0.994987f, 0, -0.1f);
    expect_rgb(shade_preview_pixel(material, input, light), 0.8f, 0.4f, 0.2f);
    material.bias = -0.2f;  // boundary moves past this normal
    expect_rgb(shade_preview_pixel(material, input, light), 0.4f, 0.2f, 0.1f);
}

TEST(PreviewShading, Rim) {
    PreviewMaterial material;
    material.base[0] = material.base[1] = material.base[2] = 0.5f;
    material.shade[0] = material.shade[1] = material.shade[2] = 0.5f;
    material.rim = 1.0f;
    const float light[3] = {1, 0, 0};
    // Silhouette facing the rim direction: full rim, col += col*0.9 + 0.05.
    ShadeInput input = shade_input(1, 0, 0);
    input.view_dir[0] = 0;
    input.view_dir[1] = 1;
    input.view_dir[2] = 0;
    expect_rgb(shade_preview_pixel(material, input, light), 1.0f, 1.0f, 1.0f);
    // Silhouette facing away from the rim direction: no rim.
    input.normal[0] = -1;
    expect_rgb(shade_preview_pixel(material, input, light), 0.5f, 0.5f, 0.5f);
    // Head-on: no fresnel, no rim.
    input = shade_input(1, 0, 0);
    input.view_dir[0] = 1;
    input.view_dir[1] = 0;
    input.view_dir[2] = 0;
    expect_rgb(shade_preview_pixel(material, input, light), 0.5f, 0.5f, 0.5f);
}

TEST(PreviewShading, QualityPassSkinAndHair) {
    // Elegantia G13/G16/G26 quality pass: off by default (painted
    // look unchanged), on with the SDF face.
    const float light[3] = {0.4f, 0.62f, 0.95f};
    PreviewMaterial skin = cel_material();
    skin.face = true;
    // Downward-facing skin (under jaw/chin) gets the warm contact
    // shadow only when quality is on.
    ShadeInput under = shade_input(0, -1, 0.2f);
    const auto plain = shade_preview_pixel(skin, under, light);
    under.quality = true;
    const auto contact = shade_preview_pixel(skin, under, light);
    EXPECT_LT(contact[0], plain[0]);
    EXPECT_LT(contact[1], plain[1] * 0.95f);
    // Grazing skin gains warm translucency (red lifts most).
    ShadeInput graze = shade_input(1, 0, 0);
    const auto graze_plain = shade_preview_pixel(skin, graze, light);
    graze.quality = true;
    const auto graze_q = shade_preview_pixel(skin, graze, light);
    EXPECT_GT(graze_q[0] - graze_plain[0], graze_q[2] - graze_plain[2]);
    EXPECT_GT(graze_q[0], graze_plain[0]);
    // Hair sheen lifts lit hair; non-face/hair materials untouched.
    PreviewMaterial hair = cel_material();
    hair.hair = true;
    ShadeInput hair_in = shade_input(0.3f, 0.2f, 0.93f);
    const auto hair_plain = shade_preview_pixel(hair, hair_in, light);
    hair_in.quality = true;
    const auto hair_q = shade_preview_pixel(hair, hair_in, light);
    EXPECT_GT(hair_q[0] + hair_q[1] + hair_q[2],
              hair_plain[0] + hair_plain[1] + hair_plain[2]);
    PreviewMaterial cloth = cel_material();
    ShadeInput cloth_in = shade_input(0, -1, 0.2f);
    cloth_in.quality = true;
    expect_rgb(shade_preview_pixel(cloth, cloth_in, light),
               plain[0], plain[1], plain[2]);
}

TEST(PreviewShading, SkinSssAndProcedural) {
    // Procedural skin texture: deterministic, albedo stays near 1
    // (a few percent, never dirty), varies with position, and the
    // fine bump fades out at full-body footprint.
    const float pos[3] = {0.01f, 0.90f, 0.03f};
    const auto proc = skin_procedural(pos, 0.0002f);
    const auto proc2 = skin_procedural(pos, 0.0002f);
    for (int i = 0; i < 3; ++i) {
        EXPECT_FLOAT_EQ(proc.albedo[i], proc2.albedo[i]);
        EXPECT_GT(proc.albedo[i], 0.85f);
        EXPECT_LT(proc.albedo[i], 1.15f);
    }
    const float pos_b[3] = {-0.02f, 0.87f, 0.035f};
    const auto proc_b = skin_procedural(pos_b, 0.0002f);
    EXPECT_TRUE(proc.albedo[0] != proc_b.albedo[0]
                || proc.albedo[1] != proc_b.albedo[1]);
    const auto proc_far = skin_procedural(pos, 0.01f);
    auto grad_len = [](const SkinProcedural& p) {
        return std::sqrt(p.bump_grad[0] * p.bump_grad[0]
                         + p.bump_grad[1] * p.bump_grad[1]
                         + p.bump_grad[2] * p.bump_grad[2]);
    };
    EXPECT_LT(grad_len(proc_far), grad_len(proc));

    // SSS terminator band: normal perpendicular to the light gets a
    // warm (red-dominant) scatter add.
    const std::array<float, 3> base = {0.98f, 0.81f, 0.70f};
    const float n_side[3] = {1, 0, 0};
    const float v_front[3] = {0, 0, 1};
    const float l_front[3] = {0, 0, 1};
    const auto term = skin_sss_term(base, n_side, v_front, l_front, 0.6f);
    EXPECT_GT(term[0], 0.02f);
    EXPECT_GT(term[0], term[1] * 2.0f);
    EXPECT_GT(term[1], term[2]);
    // Transmission: backlit grazing skin glows more than front-lit.
    const float l_back[3] = {0, 0, -1};
    const auto backlit = skin_sss_term(base, n_side, v_front, l_back, 0.6f);
    EXPECT_GT(backlit[0], term[0]);

    // Integration: plain skin material (not face) gets SSS +
    // procedural only with quality on; off is the plain cel colour.
    PreviewMaterial skin = cel_material();
    skin.skin = true;
    const float light[3] = {0, 0, 1};  // normal (1,0,0): terminator band
    ShadeInput in = shade_input(1, 0, 0);
    const auto plain = shade_preview_pixel(skin, in, light);
    in.quality = true;
    const auto shaded = shade_preview_pixel(skin, in, light);
    EXPECT_GT(shaded[0], plain[0]);
    EXPECT_GT(shaded[0] - plain[0], shaded[2] - plain[2]);

    // Dullness (くすみ): patchy over the face, blue falls most
    // (yellow-grey), amplitude stays slight.
    float max_dull = 0.0f;
    for (int i = 0; i < 24; ++i) {
        for (int j = 0; j < 24; ++j) {
            const float p[3] = {-0.04f + 0.0035f * i,
                                0.84f + 0.0045f * j, 0.055f};
            const auto pr = skin_procedural(p, 0.0002f, 1.0f);
            max_dull = std::max(max_dull, pr.dullness);
            EXPECT_GE(pr.dullness, 0.0f);
            EXPECT_LE(pr.dullness, 1.0f);
            for (int k = 0; k < 3; ++k) {
                EXPECT_GT(pr.albedo[k], 0.85f);
                EXPECT_LT(pr.albedo[k], 1.15f);
            }
        }
    }
    EXPECT_GT(max_dull, 0.5f);  // patches actually occur

    // Sebum oil zones (face only): forehead / nose / high cheek
    // shine, low cheek and non-face skin stay matte, and oil
    // lowers the roughness at the same position.
    const float forehead[3] = {0.0f, 0.925f, 0.060f};
    const float nose[3] = {0.0f, 0.880f, 0.070f};
    const float cheek_hi[3] = {0.032f, 0.880f, 0.050f};
    const float cheek_lo[3] = {0.032f, 0.845f, 0.050f};
    const auto oil_fore = skin_procedural(forehead, 0.0002f, 1.0f);
    const auto oil_nose = skin_procedural(nose, 0.0002f, 1.0f);
    const auto oil_cheek = skin_procedural(cheek_hi, 0.0002f, 1.0f);
    const auto oil_low = skin_procedural(cheek_lo, 0.0002f, 1.0f);
    const auto oil_plain = skin_procedural(nose, 0.0002f, 0.0f);
    EXPECT_GT(oil_fore.oil, 0.3f);
    EXPECT_GT(oil_nose.oil, 0.3f);
    EXPECT_GT(oil_cheek.oil, 0.2f);
    EXPECT_LT(oil_low.oil, oil_cheek.oil);
    EXPECT_FLOAT_EQ(oil_plain.oil, 0.0f);
    EXPECT_LT(oil_nose.roughness, oil_plain.roughness);

    // Oily specular (テカリ): head-on light/view, oil adds a
    // strong near-neutral highlight over matte skin.
    const float n_front[3] = {0, 0, 1};
    const auto matte = skin_sss_term(base, n_front, v_front, l_front,
                                     0.3f, 0.0f);
    const auto oily = skin_sss_term(base, n_front, v_front, l_front,
                                    0.3f, 1.0f);
    EXPECT_GT(oily[0] - matte[0], 0.05f);
    EXPECT_GT(oily[2] - matte[2], 0.04f);
    // Specular peak is soft-capped so head-on light cannot blow the
    // oily zones to white (scatter band is ~0 head-on).
    EXPECT_LT(oily[0], 0.20f);
}

TEST(PreviewShading, FlatAndTexel) {
    PreviewMaterial material = cel_material();
    material.flat = true;
    const float light[3] = {0, 0, 1};
    ShadeInput input = shade_input(0, 0, -1);  // unlit: normal irrelevant
    input.color[0] = input.color[1] = input.color[2] = 0.5f;
    expect_rgb(shade_preview_pixel(material, input, light), 0.4f, 0.2f, 0.1f);
    // Textured flat uses the texel instead of base.
    material.texture = 0;
    input.texel[0] = 0.2f;
    input.texel[1] = 0.4f;
    input.texel[2] = 0.6f;
    input.color[0] = input.color[1] = input.color[2] = 1.0f;
    expect_rgb(shade_preview_pixel(material, input, light), 0.2f, 0.4f, 0.6f);

    // Textured cel: texel replaces base, tint still shade/base.
    material.flat = false;
    input.texel[0] = 0.1f;
    input.texel[1] = 0.2f;
    input.texel[2] = 0.3f;
    input.normal[2] = 1;
    expect_rgb(shade_preview_pixel(material, input, light), 0.1f, 0.2f, 0.3f);
    input.normal[2] = -1;
    expect_rgb(shade_preview_pixel(material, input, light), 0.05f, 0.1f, 0.15f);
}

TEST(PreviewShading, Crystal) {
    PreviewMaterial material = cel_material();
    material.crystal = true;
    const float light[3] = {0, 0, 1};
    // Head-on: body = colour * 1.24, no fresnel, full specular.
    ShadeInput input = shade_input(0, 0, 1);
    input.color[0] = 0.2f;
    input.color[1] = 0.4f;
    input.color[2] = 0.6f;
    expect_rgb(shade_preview_pixel(material, input, light),
               0.2f * 1.24f + 0.85f * 0.45f, 0.4f * 1.24f + 0.45f, 0.6f * 1.24f + 0.9f * 0.45f);
    // Silhouette with black vertex colour isolates the fresnel tint.
    input = shade_input(1, 0, 0);
    input.color[0] = input.color[1] = input.color[2] = 0.0f;
    expect_rgb(shade_preview_pixel(material, input, light),
               0.10f * 0.55f, 0.62f * 0.55f, 0.42f * 0.55f);
}

TEST(PreviewShading, WireLineFactor) {
    // fwidth 0.01 per component: barycentric 0.005 is 0.5px from an edge.
    const float fw[3] = {0.01f, 0.01f, 0.01f};
    const float on_edge[3] = {0.0f, 0.5f, 0.5f};
    EXPECT_NEAR(preview_wire_line_factor(on_edge, fw, 1.0f), 1.0f, 1e-6f);
    const float half_px[3] = {0.005f, 0.4975f, 0.4975f};
    EXPECT_NEAR(preview_wire_line_factor(half_px, fw, 1.0f), 0.5f, 1e-6f);
    const float centre[3] = {1.0f / 3, 1.0f / 3, 1.0f / 3};
    EXPECT_NEAR(preview_wire_line_factor(centre, fw, 1.0f), 0.0f, 1e-6f);
    // Wider lines reach further: 1px from the edge is full coverage at
    // width 3, none at width 1.
    const float one_px[3] = {0.01f, 0.495f, 0.495f};
    EXPECT_NEAR(preview_wire_line_factor(one_px, fw, 1.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(preview_wire_line_factor(one_px, fw, 3.0f), 1.0f, 1e-6f);
    // Degenerate derivatives (huge triangle) must not produce NaN lines
    // in the interior, and the edge itself still draws.
    const float zero_fw[3] = {0.0f, 0.0f, 0.0f};
    EXPECT_NEAR(preview_wire_line_factor(centre, zero_fw, 1.0f), 0.0f, 1e-6f);
    EXPECT_NEAR(preview_wire_line_factor(on_edge, zero_fw, 1.0f), 1.0f, 1e-6f);
}

TEST(PreviewShading, WireframeComposite) {
    PreviewMaterial material = cel_material();
    const std::array<float, 3> cel{0.8f, 0.4f, 0.2f};
    const float fw[3] = {0.01f, 0.01f, 0.01f};
    const float on_edge[3] = {0.0f, 0.5f, 0.5f};
    const float centre[3] = {1.0f / 3, 1.0f / 3, 1.0f / 3};
    // No line colour on the material: the dark fallback is used.
    expect_rgb(composite_preview_wireframe(cel, material, PreviewDisplayMode::CelWireframe,
                                           on_edge, fw, 1.0f),
               kPreviewWireLineFallback[0], kPreviewWireLineFallback[1],
               kPreviewWireLineFallback[2]);
    // Cel+wire away from edges is exactly the cel colour; cel mode and
    // the reserved formula mode never touch the colour.
    expect_rgb(composite_preview_wireframe(cel, material, PreviewDisplayMode::CelWireframe,
                                           centre, fw, 1.0f),
               0.8f, 0.4f, 0.2f);
    expect_rgb(composite_preview_wireframe(cel, material, PreviewDisplayMode::Cel,
                                           on_edge, fw, 1.0f),
               0.8f, 0.4f, 0.2f);
    expect_rgb(composite_preview_wireframe(cel, material,
                                           PreviewDisplayMode::FormulaWireframe,
                                           on_edge, fw, 1.0f),
               0.8f, 0.4f, 0.2f);
    // Wireframe alone: faint fill (cel mixed toward the background)
    // between lines, line colour on them.
    const auto fill = composite_preview_wireframe(
        cel, material, PreviewDisplayMode::Wireframe, centre, fw, 1.0f);
    for (int i = 0; i < 3; ++i)
        EXPECT_NEAR(fill[i],
                    kPreviewWireFillBackground[i]
                        + (cel[i] - kPreviewWireFillBackground[i]) * kPreviewWireFillCelMix,
                    1e-6f);
    // A material line colour wins over the fallback.
    material.has_line = true;
    material.line[0] = 0.1f;
    material.line[1] = 0.2f;
    material.line[2] = 0.3f;
    expect_rgb(composite_preview_wireframe(cel, material, PreviewDisplayMode::Wireframe,
                                           on_edge, fw, 1.0f),
               0.1f, 0.2f, 0.3f);
}

TEST(PreviewShading, MjFourPointLighting) {
    // Mj indoor scene: key from above, flame brooch at the bow-tie
    // centre,
    // window daylight fill from the front, hemisphere ambient mostly
    // from above. Each point is maskable for contribution checks.
    const MjLightingParams params;
    const float face_pos[3] = {0.0f, 0.88f, 0.05f};
    const float front_n[3] = {0.0f, 0.0f, 1.0f};
    const float up_n[3] = {0.0f, 1.0f, 0.0f};
    const float down_n[3] = {0.0f, -1.0f, 0.0f};
    const float back_n[3] = {0.0f, 0.0f, -1.0f};
    auto factor = [&](unsigned mask, const float n[3], const float pos[3],
                      float time = 0.0f) {
        return mj_lighting_factor(params, mask, time, n, pos, 0.0f, 1.0f);
    };
    // Ambient comes mostly from above: up-facing >> down-facing.
    const auto amb_up = factor(kMjLightAmbient, up_n, face_pos);
    const auto amb_down = factor(kMjLightAmbient, down_n, face_pos);
    EXPECT_GT(amb_up.factor[2], amb_down.factor[2] * 1.8f);
    // Key from above: up-facing lit, down-facing on the cel floor.
    const auto key_up = factor(kMjLightKey, up_n, face_pos);
    const auto key_down = factor(kMjLightKey, down_n, face_pos);
    EXPECT_GT(key_up.factor[0], key_down.factor[0] * 2.0f);
    // Window fill from the front: front-facing catches daylight,
    // back-facing only the wrap tail; daylight is blue-leaning.
    const auto win_front = factor(kMjLightWindow, front_n, face_pos);
    const auto win_back = factor(kMjLightWindow, back_n, face_pos);
    EXPECT_GT(win_front.factor[2], win_back.factor[2] * 3.0f);
    EXPECT_GT(win_front.factor[2], win_front.factor[0]);
    // Window frame bars dim the fill at the bar position vs between.
    const float bar_pos[3] = {0.085f, 0.75f, 0.05f};
    const float gap_pos[3] = {0.045f, 0.75f, 0.05f};
    EXPECT_LT(factor(kMjLightWindow, front_n, bar_pos).factor[2],
              factor(kMjLightWindow, front_n, gap_pos).factor[2]);
    // Brooch: warm (R >> B), reaches the jaw underside from below,
    // and falls off with distance from the chest.
    const float jaw_pos[3] = {0.0f, 0.83f, 0.04f};
    const auto brooch_jaw = factor(kMjLightBrooch, down_n, jaw_pos);
    EXPECT_GT(brooch_jaw.brooch, 0.05f);
    EXPECT_GT(brooch_jaw.factor[0], brooch_jaw.factor[2] * 3.0f);
    const float foot_pos[3] = {0.0f, 0.05f, 0.03f};
    EXPECT_LT(factor(kMjLightBrooch, front_n, foot_pos).brooch,
              brooch_jaw.brooch * 0.3f);
    // Flicker varies over time, stays bounded, and amount 0 is steady.
    float lo = 10.0f, hi = 0.0f;
    for (int i = 0; i <= 60; ++i) {
        const float f = mj_flame_flicker(i * 0.05f, 1.0f);
        lo = std::min(lo, f);
        hi = std::max(hi, f);
    }
    EXPECT_GT(hi - lo, 0.08f);
    EXPECT_GE(lo, 0.70f);
    EXPECT_LE(hi, 1.30f);
    EXPECT_FLOAT_EQ(mj_flame_flicker(1.23f, 0.0f), 1.0f);
    // All four together: front face is lit but soft-capped, and the
    // mask really isolates single points.
    const auto all = factor(kMjLightAll, front_n, face_pos);
    for (int i = 0; i < 3; ++i) {
        EXPECT_GT(all.factor[i], 0.45f);
        EXPECT_LT(all.factor[i], 1.30f);
    }
    // The brooch sits exactly at the bow-tie (knot) centre, not on
    // the chest front: Banko v5 knot (0, 1.252, 0.095) m normalized.
    EXPECT_FLOAT_EQ(params.brooch_pos[0], 0.0f);
    EXPECT_FLOAT_EQ(params.brooch_pos[1], 0.793f);
    EXPECT_FLOAT_EQ(params.brooch_pos[2], 0.060f);
    const auto none = factor(0, front_n, face_pos);
    expect_rgb(none.factor, 0.0f, 0.0f, 0.0f);
    EXPECT_FLOAT_EQ(none.brooch, 0.0f);
    // Through shade_preview_pixel: off is the plain cel colour, on
    // multiplies the albedo by the factor; flat materials shade too.
    const PreviewMaterial material = cel_material();
    const float light[3] = {0, 0, 1};
    ShadeInput input = shade_input(0, 0, 1);
    input.model_pos[0] = face_pos[0];
    input.model_pos[1] = face_pos[1];
    input.model_pos[2] = face_pos[2];
    expect_rgb(shade_preview_pixel(material, input, light), 0.8f, 0.4f, 0.2f);
    input.mj_lighting = true;
    const auto lit = shade_preview_pixel(material, input, light);
    EXPECT_NEAR(lit[0], 0.8f * all.factor[0], 1e-5f);
    EXPECT_NEAR(lit[2], 0.2f * all.factor[2], 1e-5f);
    PreviewMaterial flat = cel_material();
    flat.flat = true;
    const auto flat_lit = shade_preview_pixel(flat, input, light);
    EXPECT_NEAR(flat_lit[0], 0.8f * all.factor[0], 1e-5f);
    // Frame propagation + capture-API parsing.
    PoseCameraState state;
    state.mj_lighting = true;
    state.mj_light_mask = kMjLightKey | kMjLightBrooch;
    const PreviewFrame frame = make_preview_frame(state, 0.6f, 1.0f, 2.5f,
                                                  false, 900.0f, 1.579f);
    EXPECT_FLOAT_EQ(frame.mj0[0], 1.0f);
    EXPECT_FLOAT_EQ(frame.mj0[1], 2.5f);
    EXPECT_FLOAT_EQ(frame.mj0[2], 3.0f);
    EXPECT_FLOAT_EQ(frame.mj4[1], params.brooch_pos[1]);
    EXPECT_EQ(parse_mj_lighting("mj"), std::optional<bool>(true));
    EXPECT_EQ(parse_mj_lighting("off"), std::optional<bool>(false));
    EXPECT_EQ(parse_mj_lighting(""), std::nullopt);
    EXPECT_EQ(parse_mj_light_mask("15"), std::optional<unsigned>(15u));
    EXPECT_EQ(parse_mj_light_mask("16"), std::nullopt);
    EXPECT_EQ(parse_mj_light_mask("x"), std::nullopt);
}

} // namespace
} // namespace ergo::studio::plugins::asset_import
