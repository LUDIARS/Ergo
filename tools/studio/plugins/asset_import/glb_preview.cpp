#include "glb_preview.h"

#include "ergo/common/json_min.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace ergo::studio::plugins::asset_import {
namespace {

using ergo::common::jsonm::JsonValue;

// Input limits: a preview must not let a hostile or corrupt GLB allocate
// unbounded memory. The reference models are ~10 MB / 130k source vertices /
// 760k expanded vertices / two 2048px textures, well inside these.
constexpr size_t kMaxInputBytes = 256u << 20;
constexpr uint64_t kMaxExpandedVertices = 4'000'000;
constexpr size_t kMaxNodes = 100'000;
constexpr size_t kMaxMaterials = 4096;
constexpr size_t kMaxJoints = 4096;
constexpr int kMaxTextureDim = 8192;
constexpr uint64_t kMaxTexturePixels = 16'777'216;       // per texture
constexpr uint64_t kMaxTotalTexturePixels = 67'108'864;  // all textures
constexpr int kMaxNodeDepth = 2048;

[[noreturn]] void fail(const std::string& message) {
    throw std::runtime_error("glb preview: " + message);
}

// ---- JSON helpers -----------------------------------------------------------

const JsonValue* field(const JsonValue& object, const char* key) {
    return object.is_object() ? object.find(key) : nullptr;
}

const std::vector<JsonValue>* array_field(const JsonValue& object, const char* key) {
    const JsonValue* v = field(object, key);
    return v && v->is_array() && v->a ? v->a.get() : nullptr;
}

double number_field(const JsonValue& object, const char* key, double fallback) {
    const JsonValue* v = field(object, key);
    return v && v->is_number() && std::isfinite(v->n) ? v->n : fallback;
}

// A glTF index field: absent -> -1, present but not a non-negative integer
// -> hard failure (corrupt file, not a preview we can guess at).
int index_field(const JsonValue& object, const char* key) {
    const JsonValue* v = field(object, key);
    if (!v) return -1;
    if (!v->is_number() || v->n < 0 || v->n > 1e9 || std::floor(v->n) != v->n)
        fail(std::string("invalid index field ") + key);
    return static_cast<int>(v->n);
}

bool truthy(const JsonValue* v) {
    if (!v) return false;
    if (v->is_bool()) return v->b;
    if (v->is_number()) return v->n != 0;
    if (v->is_string()) return !v->s.empty();
    return false;
}

// "#RRGGBB" (the '#' and a short "#RGB" are tolerated) -> linear RGB.
// Three.js with ColorManagement enabled treats a hex colour as sRGB and
// converts to the linear working space; material extras follow that.
bool parse_hex_color(const JsonValue* v, float out[3]) {
    if (!v || !v->is_string()) return false;
    const std::string& s = v->s;
    size_t pos = (!s.empty() && s[0] == '#') ? 1 : 0;
    auto hex = [&](size_t i) -> int {
        if (i >= s.size()) return -1;
        const char c = s[i];
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    int rgb[3];
    if (s.size() - pos == 6) {
        for (int i = 0; i < 3; ++i) {
            const int hi = hex(pos + 2 * i), lo = hex(pos + 2 * i + 1);
            if (hi < 0 || lo < 0) return false;
            rgb[i] = hi * 16 + lo;
        }
    } else if (s.size() - pos == 3) {
        for (int i = 0; i < 3; ++i) {
            const int h = hex(pos + i);
            if (h < 0) return false;
            rgb[i] = h * 17;
        }
    } else {
        return false;
    }
    for (int i = 0; i < 3; ++i) {
        const float c = rgb[i] / 255.0f;
        out[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }
    return true;
}

// ---- small linear algebra (column-major, glTF order) ------------------------

struct Mat4 {
    float m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

Mat4 multiply(const Mat4& a, const Mat4& b) {
    Mat4 r;
    for (int c = 0; c < 4; ++c)
        for (int row = 0; row < 4; ++row) {
            float sum = 0;
            for (int k = 0; k < 4; ++k) sum += a.m[k * 4 + row] * b.m[c * 4 + k];
            r.m[c * 4 + row] = sum;
        }
    return r;
}

std::array<float, 3> transform_point(const Mat4& m, const float p[3]) {
    return {m.m[0] * p[0] + m.m[4] * p[1] + m.m[8] * p[2] + m.m[12],
            m.m[1] * p[0] + m.m[5] * p[1] + m.m[9] * p[2] + m.m[13],
            m.m[2] * p[0] + m.m[6] * p[1] + m.m[10] * p[2] + m.m[14]};
}

// Inverse-transpose of the upper 3x3 (row-major), for normals/outlines
// under non-uniform scale. Falls back to the plain 3x3 when singular.
std::array<float, 9> normal_matrix(const Mat4& m) {
    const float a = m.m[0], b = m.m[4], c = m.m[8];
    const float d = m.m[1], e = m.m[5], f = m.m[9];
    const float g = m.m[2], h = m.m[6], i = m.m[10];
    const float det = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);
    if (std::abs(det) < 1e-20f) return {a, b, c, d, e, f, g, h, i};
    const float s = 1.0f / det;
    // Cofactor matrix / det == inverse-transpose.
    return {(e * i - f * h) * s, (f * g - d * i) * s, (d * h - e * g) * s,
            (c * h - b * i) * s, (a * i - c * g) * s, (b * g - a * h) * s,
            (b * f - c * e) * s, (c * d - a * f) * s, (a * e - b * d) * s};
}

std::array<float, 3> transform_dir(const std::array<float, 9>& m, const float p[3]) {
    return {m[0] * p[0] + m[1] * p[1] + m[2] * p[2],
            m[3] * p[0] + m[4] * p[1] + m[5] * p[2],
            m[6] * p[0] + m[7] * p[1] + m[8] * p[2]};
}

Mat4 node_local_matrix(const JsonValue& node) {
    if (const JsonValue* matrix = field(node, "matrix")) {
        if (!matrix->is_array() || !matrix->a || matrix->a->size() != 16)
            fail("node matrix must have 16 elements");
        Mat4 m;
        for (int i = 0; i < 16; ++i) {
            const JsonValue& v = (*matrix->a)[i];
            if (!v.is_number() || !std::isfinite(v.n)) fail("node matrix is not numeric");
            m.m[i] = static_cast<float>(v.n);
        }
        return m;
    }
    auto vec = [&](const char* key, int n, float fallback, float* out) {
        for (int i = 0; i < n; ++i) out[i] = fallback;
        const std::vector<JsonValue>* a = array_field(node, key);
        if (!a) return;
        if (static_cast<int>(a->size()) != n) fail(std::string("node ") + key + " has wrong size");
        for (int i = 0; i < n; ++i) {
            if (!(*a)[i].is_number() || !std::isfinite((*a)[i].n))
                fail(std::string("node ") + key + " is not numeric");
            out[i] = static_cast<float>((*a)[i].n);
        }
    };
    float t[3], q[4] = {0, 0, 0, 1}, s[3];
    vec("translation", 3, 0, t);
    vec("rotation", 4, 0, q);
    q[3] = field(node, "rotation") ? q[3] : 1.0f;
    vec("scale", 3, 1, s);
    const float qlen = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (qlen < 1e-12f) fail("node rotation quaternion is zero");
    const float x = q[0] / qlen, y = q[1] / qlen, z = q[2] / qlen, w = q[3] / qlen;
    Mat4 m;
    m.m[0] = (1 - 2 * (y * y + z * z)) * s[0];
    m.m[1] = 2 * (x * y + z * w) * s[0];
    m.m[2] = 2 * (x * z - y * w) * s[0];
    m.m[4] = 2 * (x * y - z * w) * s[1];
    m.m[5] = (1 - 2 * (x * x + z * z)) * s[1];
    m.m[6] = 2 * (y * z + x * w) * s[1];
    m.m[8] = 2 * (x * z + y * w) * s[2];
    m.m[9] = 2 * (y * z - x * w) * s[2];
    m.m[10] = (1 - 2 * (x * x + y * y)) * s[2];
    m.m[12] = t[0];
    m.m[13] = t[1];
    m.m[14] = t[2];
    return m;
}

// ---- accessor reading --------------------------------------------------------

struct AccessorInfo {
    size_t offset = 0;   // byte offset of element 0 in the BIN chunk
    size_t stride = 0;   // bytes between elements
    int component_type = 0;
    bool normalized = false;
    uint32_t count = 0;
    int components = 0;
};

int component_size(int component_type) {
    switch (component_type) {
        case 5120: case 5121: return 1;   // BYTE / UNSIGNED_BYTE
        case 5122: case 5123: return 2;   // SHORT / UNSIGNED_SHORT
        case 5125: case 5126: return 4;   // UNSIGNED_INT / FLOAT
        default: return 0;
    }
}

int type_components(const std::string& type) {
    if (type == "SCALAR") return 1;
    if (type == "VEC2") return 2;
    if (type == "VEC3") return 3;
    if (type == "VEC4") return 4;
    if (type == "MAT2") return 4;
    if (type == "MAT3") return 9;
    if (type == "MAT4") return 16;
    return 0;
}

class GltfData {
  public:
    JsonValue root;
    const uint8_t* bin = nullptr;
    size_t bin_size = 0;

    const std::vector<JsonValue>& array_or_empty(const char* key) const {
        static const std::vector<JsonValue> kEmpty;
        const std::vector<JsonValue>* a = array_field(root, key);
        return a ? *a : kEmpty;
    }

    // Byte range of a bufferView inside the BIN chunk (buffer 0 only;
    // external buffers are unsupported).
    std::pair<size_t, size_t> buffer_view_range(int index) const {
        const auto& views = array_or_empty("bufferViews");
        if (index < 0 || index >= static_cast<int>(views.size()))
            fail("bufferView index out of range");
        const JsonValue& view = views[index];
        if (index_field(view, "buffer") > 0) fail("external buffers are unsupported");
        const double offset = number_field(view, "byteOffset", 0);
        const double length = number_field(view, "byteLength", -1);
        if (offset < 0 || length < 0 || offset > static_cast<double>(bin_size) ||
            length > static_cast<double>(bin_size) - offset)
            fail("bufferView range outside the BIN chunk");
        return {static_cast<size_t>(offset), static_cast<size_t>(length)};
    }

    AccessorInfo accessor(int index) const {
        const auto& accessors = array_or_empty("accessors");
        if (index < 0 || index >= static_cast<int>(accessors.size()))
            fail("accessor index out of range");
        const JsonValue& acc = accessors[index];
        if (field(acc, "sparse")) fail("sparse accessors are unsupported");
        AccessorInfo info;
        info.component_type = static_cast<int>(number_field(acc, "componentType", 0));
        info.normalized = truthy(field(acc, "normalized"));
        const JsonValue* type = field(acc, "type");
        info.components = type && type->is_string() ? type_components(type->s) : 0;
        const double count = number_field(acc, "count", -1);
        if (component_size(info.component_type) == 0 || info.components == 0 || count < 0 ||
            count > 1e9)
            fail("accessor has an unsupported type");
        info.count = static_cast<uint32_t>(count);

        const int view_index = index_field(acc, "bufferView");
        if (view_index < 0) fail("accessor without bufferView is unsupported");
        const auto [view_offset, view_length] = buffer_view_range(view_index);
        const JsonValue& view = array_or_empty("bufferViews")[view_index];

        const size_t elem_size =
            static_cast<size_t>(component_size(info.component_type)) * info.components;
        const double stride = number_field(view, "byteStride", 0);
        if (stride < 0 || stride > (1u << 20)) fail("bufferView byteStride is invalid");
        info.stride = stride > 0 ? static_cast<size_t>(stride) : elem_size;
        if (info.stride < elem_size) fail("bufferView byteStride is invalid");
        const double acc_offset = number_field(acc, "byteOffset", 0);
        if (acc_offset < 0 || acc_offset > static_cast<double>(view_length))
            fail("accessor byteOffset outside its bufferView");
        info.offset = view_offset + static_cast<size_t>(acc_offset);
        if (info.count > 0) {
            const uint64_t span = static_cast<uint64_t>(acc_offset) +
                                  static_cast<uint64_t>(info.count - 1) * info.stride + elem_size;
            if (span > view_length) fail("accessor range outside its bufferView");
        }
        return info;
    }

    float read_float(const AccessorInfo& info, uint32_t element, int component) const {
        const uint8_t* p = bin + info.offset + static_cast<size_t>(element) * info.stride +
                           static_cast<size_t>(component) * component_size(info.component_type);
        switch (info.component_type) {
            case 5126: {
                float v;
                std::memcpy(&v, p, 4);
                return v;
            }
            case 5120: {
                const int8_t v = static_cast<int8_t>(*p);
                return info.normalized ? std::max(v / 127.0f, -1.0f) : static_cast<float>(v);
            }
            case 5121:
                return info.normalized ? *p / 255.0f : static_cast<float>(*p);
            case 5122: {
                int16_t v;
                std::memcpy(&v, p, 2);
                return info.normalized ? std::max(v / 32767.0f, -1.0f) : static_cast<float>(v);
            }
            case 5123: {
                uint16_t v;
                std::memcpy(&v, p, 2);
                return info.normalized ? v / 65535.0f : static_cast<float>(v);
            }
            case 5125: {
                uint32_t v;
                std::memcpy(&v, p, 4);
                return info.normalized ? static_cast<float>(v / 4294967295.0)
                                       : static_cast<float>(v);
            }
            default:
                fail("unsupported component type");
        }
    }

    uint32_t read_uint(const AccessorInfo& info, uint32_t element, int component) const {
        const uint8_t* p = bin + info.offset + static_cast<size_t>(element) * info.stride +
                           static_cast<size_t>(component) * component_size(info.component_type);
        switch (info.component_type) {
            case 5121: return *p;
            case 5123: {
                uint16_t v;
                std::memcpy(&v, p, 2);
                return v;
            }
            case 5125: {
                uint32_t v;
                std::memcpy(&v, p, 4);
                return v;
            }
            default:
                fail("index/joint accessor must be unsigned integer");
        }
    }
};

// ---- PNG decoding (embedded textures; no external dependency) ---------------
//
// Only what the preview needs: 8-bit, non-interlaced, colour types
// 0 (grey), 2 (RGB), 3 (palette), 4 (grey+alpha), 6 (RGBA), with tRNS.
// Anything else -- and JPEG, which is not decoded at all -- returns nullopt
// and the material falls back to its base colour. The inflate below is a
// from-scratch RFC 1951 decoder; output is capped at the exact size the
// IHDR implies, so a zip-bomb IDAT cannot expand past it.

struct BitReader {
    const uint8_t* data;
    size_t size;
    size_t pos = 0;
    uint32_t bitbuf = 0;
    int bitcnt = 0;

    // Next `need` bits (LSB-first), or -1 past the end.
    int bits(int need) {
        while (bitcnt < need) {
            if (pos >= size) return -1;
            bitbuf |= static_cast<uint32_t>(data[pos++]) << bitcnt;
            bitcnt += 8;
        }
        const int value = static_cast<int>(bitbuf & ((1u << need) - 1u));
        bitbuf >>= need;
        bitcnt -= need;
        return value;
    }
    void align_byte() {
        const int drop = bitcnt % 8;
        bitbuf >>= drop;
        bitcnt -= drop;
    }
};

// Canonical Huffman code (puff-style decoding).
struct Huffman {
    uint16_t counts[16] = {};
    std::vector<uint16_t> symbols;

    // Build from per-symbol code lengths. Rejects over-subscribed codes;
    // an incomplete code is accepted only for the single-code case RFC 1951
    // encoders emit for a lone distance code (and an empty code, which then
    // fails if actually used).
    bool build(const uint8_t* lengths, int n) {
        std::memset(counts, 0, sizeof(counts));
        for (int i = 0; i < n; ++i) {
            if (lengths[i] > 15) return false;
            counts[lengths[i]]++;
        }
        if (counts[0] == n) {  // empty code
            symbols.clear();
            return true;
        }
        int left = 1;
        for (int len = 1; len <= 15; ++len) {
            left <<= 1;
            left -= counts[len];
            if (left < 0) return false;
        }
        if (left > 0 && n - counts[0] != 1) return false;
        uint16_t offs[16] = {};
        offs[1] = 0;
        for (int len = 1; len < 15; ++len) offs[len + 1] = offs[len] + counts[len];
        symbols.assign(n - counts[0], 0);
        for (int i = 0; i < n; ++i)
            if (lengths[i] != 0) symbols[offs[lengths[i]]++] = static_cast<uint16_t>(i);
        return true;
    }

    int decode(BitReader& reader) const {
        int code = 0, first = 0, index = 0;
        for (int len = 1; len <= 15; ++len) {
            const int bit = reader.bits(1);
            if (bit < 0) return -1;
            code |= bit;
            const int count = counts[len];
            if (code - first < count) return symbols[index + (code - first)];
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }
};

bool inflate_block(BitReader& reader, const Huffman& lit, const Huffman& dist,
                   std::vector<uint8_t>& out, size_t expected) {
    static constexpr uint16_t kLengthBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static constexpr uint8_t kLengthExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static constexpr uint16_t kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    static constexpr uint8_t kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
    for (;;) {
        const int symbol = lit.decode(reader);
        if (symbol < 0) return false;
        if (symbol < 256) {
            if (out.size() >= expected) return false;
            out.push_back(static_cast<uint8_t>(symbol));
        } else if (symbol == 256) {
            return true;
        } else {
            if (symbol > 285) return false;
            const int li = symbol - 257;
            int length = kLengthBase[li];
            if (kLengthExtra[li]) {
                const int extra = reader.bits(kLengthExtra[li]);
                if (extra < 0) return false;
                length += extra;
            }
            const int dist_symbol = dist.decode(reader);
            if (dist_symbol < 0 || dist_symbol > 29) return false;
            int distance = kDistBase[dist_symbol];
            if (kDistExtra[dist_symbol]) {
                const int extra = reader.bits(kDistExtra[dist_symbol]);
                if (extra < 0) return false;
                distance += extra;
            }
            if (static_cast<size_t>(distance) > out.size()) return false;
            if (out.size() + static_cast<size_t>(length) > expected) return false;
            size_t from = out.size() - static_cast<size_t>(distance);
            for (int i = 0; i < length; ++i) out.push_back(out[from++]);
        }
    }
}

// zlib stream (RFC 1950) -> exactly `expected` bytes.
std::optional<std::vector<uint8_t>> zlib_decompress(const uint8_t* data, size_t size,
                                                    size_t expected) {
    if (size < 2 + 4) return std::nullopt;
    const int cmf = data[0], flg = data[1];
    if ((cmf & 0x0f) != 8 || ((cmf << 8) + flg) % 31 != 0 || (flg & 0x20)) return std::nullopt;
    // Adler-32 is the last 4 bytes; the deflate stream is everything between.
    const uint32_t adler_expected = (static_cast<uint32_t>(data[size - 4]) << 24) |
                                    (static_cast<uint32_t>(data[size - 3]) << 16) |
                                    (static_cast<uint32_t>(data[size - 2]) << 8) |
                                    static_cast<uint32_t>(data[size - 1]);
    BitReader reader{data + 2, size - 2 - 4};
    std::vector<uint8_t> out;
    out.reserve(expected);
    for (;;) {
        const int bfinal = reader.bits(1);
        const int btype = reader.bits(2);
        if (bfinal < 0 || btype < 0 || btype == 3) return std::nullopt;
        if (btype == 0) {
            reader.align_byte();
            const int len_lo = reader.bits(8), len_hi = reader.bits(8);
            const int nlen_lo = reader.bits(8), nlen_hi = reader.bits(8);
            if (len_lo < 0 || len_hi < 0 || nlen_lo < 0 || nlen_hi < 0) return std::nullopt;
            const int length = len_lo | (len_hi << 8);
            if (length != ((~(nlen_lo | (nlen_hi << 8))) & 0xffff)) return std::nullopt;
            if (out.size() + static_cast<size_t>(length) > expected) return std::nullopt;
            for (int i = 0; i < length; ++i) {
                const int byte = reader.bits(8);
                if (byte < 0) return std::nullopt;
                out.push_back(static_cast<uint8_t>(byte));
            }
        } else {
            Huffman lit, dist;
            if (btype == 1) {
                uint8_t lit_lengths[288], dist_lengths[32];
                for (int i = 0; i < 144; ++i) lit_lengths[i] = 8;
                for (int i = 144; i < 256; ++i) lit_lengths[i] = 9;
                for (int i = 256; i < 280; ++i) lit_lengths[i] = 7;
                for (int i = 280; i < 288; ++i) lit_lengths[i] = 8;
                for (int i = 0; i < 32; ++i) dist_lengths[i] = 5;
                if (!lit.build(lit_lengths, 288) || !dist.build(dist_lengths, 32))
                    return std::nullopt;
            } else {
                const int hlit = reader.bits(5), hdist = reader.bits(5), hclen = reader.bits(4);
                if (hlit < 0 || hdist < 0 || hclen < 0) return std::nullopt;
                static constexpr uint8_t kOrder[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10,
                                                       5,  11, 4,  12, 3, 13, 2, 14, 1, 15};
                uint8_t code_lengths[19] = {};
                for (int i = 0; i < hclen + 4; ++i) {
                    const int len = reader.bits(3);
                    if (len < 0) return std::nullopt;
                    code_lengths[kOrder[i]] = static_cast<uint8_t>(len);
                }
                Huffman code;
                if (!code.build(code_lengths, 19)) return std::nullopt;
                uint8_t lengths[288 + 32] = {};
                const int total = (hlit + 257) + (hdist + 1);
                int i = 0;
                while (i < total) {
                    const int symbol = code.decode(reader);
                    if (symbol < 0) return std::nullopt;
                    if (symbol < 16) {
                        lengths[i++] = static_cast<uint8_t>(symbol);
                    } else if (symbol == 16) {
                        if (i == 0) return std::nullopt;
                        const int repeat = reader.bits(2);
                        if (repeat < 0 || i + 3 + repeat > total) return std::nullopt;
                        for (int k = 0; k < 3 + repeat; ++k) {
                            lengths[i] = lengths[i - 1];
                            ++i;
                        }
                    } else {
                        const int extra_bits = symbol == 17 ? 3 : 7;
                        const int base = symbol == 17 ? 3 : 11;
                        const int repeat = reader.bits(extra_bits);
                        if (repeat < 0 || i + base + repeat > total) return std::nullopt;
                        i += base + repeat;  // lengths[] already zero
                    }
                }
                if (lengths[256] == 0) return std::nullopt;  // no end-of-block code
                if (!lit.build(lengths, hlit + 257) ||
                    !dist.build(lengths + hlit + 257, hdist + 1))
                    return std::nullopt;
            }
            if (!inflate_block(reader, lit, dist, out, expected)) return std::nullopt;
        }
        if (bfinal) break;
    }
    if (out.size() != expected) return std::nullopt;
    uint32_t a = 1, b = 0;
    for (const uint8_t byte : out) {
        a = (a + byte) % 65521;
        b = (b + a) % 65521;
    }
    if (((b << 16) | a) != adler_expected) return std::nullopt;
    return out;
}

uint32_t read_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

std::optional<PreviewTexture> decode_png(const uint8_t* data, size_t size) {
    static constexpr uint8_t kSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (size < 8 || std::memcmp(data, kSignature, 8) != 0) return std::nullopt;
    int width = 0, height = 0, channels = 0, color_type = -1;
    std::vector<uint8_t> palette, trns, idat;
    bool have_ihdr = false, have_iend = false;
    size_t pos = 8;
    while (pos + 8 <= size) {
        const uint32_t length = read_be32(data + pos);
        const uint8_t* type = data + pos + 4;
        if (length > size || pos + 12 + static_cast<size_t>(length) > size) return std::nullopt;
        const uint8_t* chunk = data + pos + 8;
        if (std::memcmp(type, "IHDR", 4) == 0) {
            if (have_ihdr || length != 13) return std::nullopt;
            have_ihdr = true;
            width = static_cast<int>(read_be32(chunk));
            height = static_cast<int>(read_be32(chunk + 4));
            const int bit_depth = chunk[8];
            color_type = chunk[9];
            if (width <= 0 || height <= 0 || width > kMaxTextureDim || height > kMaxTextureDim ||
                static_cast<uint64_t>(width) * height > kMaxTexturePixels)
                return std::nullopt;
            if (bit_depth != 8 || chunk[10] != 0 || chunk[11] != 0 || chunk[12] != 0)
                return std::nullopt;  // 16-bit / interlaced: unsupported
            switch (color_type) {
                case 0: channels = 1; break;
                case 2: channels = 3; break;
                case 3: channels = 1; break;
                case 4: channels = 2; break;
                case 6: channels = 4; break;
                default: return std::nullopt;
            }
        } else if (std::memcmp(type, "PLTE", 4) == 0) {
            palette.assign(chunk, chunk + length);
        } else if (std::memcmp(type, "tRNS", 4) == 0) {
            trns.assign(chunk, chunk + length);
        } else if (std::memcmp(type, "IDAT", 4) == 0) {
            if (idat.size() + length > (64u << 20)) return std::nullopt;
            idat.insert(idat.end(), chunk, chunk + length);
        } else if (std::memcmp(type, "IEND", 4) == 0) {
            have_iend = true;
            break;
        }
        pos += 12 + length;
    }
    if (!have_ihdr || !have_iend || idat.empty()) return std::nullopt;
    if (color_type == 3 && palette.size() < 3) return std::nullopt;

    const size_t row_bytes = static_cast<size_t>(width) * channels;
    const auto raw = zlib_decompress(idat.data(), idat.size(),
                                     static_cast<size_t>(height) * (1 + row_bytes));
    if (!raw) return std::nullopt;

    // Unfilter (bpp == channels at bit depth 8).
    std::vector<uint8_t> pixels(static_cast<size_t>(height) * row_bytes);
    for (int y = 0; y < height; ++y) {
        const uint8_t filter = (*raw)[static_cast<size_t>(y) * (1 + row_bytes)];
        const uint8_t* src = raw->data() + static_cast<size_t>(y) * (1 + row_bytes) + 1;
        uint8_t* dst = pixels.data() + static_cast<size_t>(y) * row_bytes;
        const uint8_t* prev = y > 0 ? dst - row_bytes : nullptr;
        for (size_t x = 0; x < row_bytes; ++x) {
            const int a = x >= static_cast<size_t>(channels) ? dst[x - channels] : 0;
            const int b = prev ? prev[x] : 0;
            const int c = prev && x >= static_cast<size_t>(channels) ? prev[x - channels] : 0;
            int predictor = 0;
            switch (filter) {
                case 0: predictor = 0; break;
                case 1: predictor = a; break;
                case 2: predictor = b; break;
                case 3: predictor = (a + b) / 2; break;
                case 4: {
                    const int p = a + b - c;
                    const int pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
                    predictor = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
                    break;
                }
                default: return std::nullopt;
            }
            dst[x] = static_cast<uint8_t>(src[x] + predictor);
        }
    }

    PreviewTexture texture;
    texture.width = width;
    texture.height = height;
    texture.rgba.resize(static_cast<size_t>(width) * height * 4);
    for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i) {
        const uint8_t* src = &pixels[i * channels];
        uint8_t* dst = &texture.rgba[i * 4];
        dst[3] = 255;
        switch (color_type) {
            case 0:
                dst[0] = dst[1] = dst[2] = src[0];
                if (trns.size() >= 2 && src[0] == ((trns[0] << 8) | trns[1])) dst[3] = 0;
                break;
            case 2:
                dst[0] = src[0];
                dst[1] = src[1];
                dst[2] = src[2];
                if (trns.size() >= 6 && src[0] == ((trns[0] << 8) | trns[1]) &&
                    src[1] == ((trns[2] << 8) | trns[3]) && src[2] == ((trns[4] << 8) | trns[5]))
                    dst[3] = 0;
                break;
            case 3: {
                const size_t index = src[0];
                if (index * 3 + 2 >= palette.size()) return std::nullopt;
                dst[0] = palette[index * 3];
                dst[1] = palette[index * 3 + 1];
                dst[2] = palette[index * 3 + 2];
                if (index < trns.size()) dst[3] = trns[index];
                break;
            }
            case 4:
                dst[0] = dst[1] = dst[2] = src[0];
                dst[3] = src[1];
                break;
            case 6:
                std::memcpy(dst, src, 4);
                break;
        }
    }
    return texture;
}

// ---- scene construction ------------------------------------------------------

struct JointSet {
    std::vector<Mat4> matrices;                    // joint world * inverse bind
    std::vector<std::array<float, 9>> normals;     // matching normal matrices
};

struct DrawAccumulator {
    std::vector<PreviewVertex> vertices;
    std::vector<PreviewDraw> draws;
};

class Loader {
  public:
    explicit Loader(GltfData data) : data_(std::move(data)) {}

    PreviewScene run() {
        build_materials();
        compute_world_matrices();
        DrawAccumulator opaque, transparent;
        visited_.assign(data_.array_or_empty("nodes").size(), 0);
        for (const int root : scene_roots()) visit_node(root, 0, opaque, transparent);

        PreviewScene scene;
        scene.materials = std::move(materials_);
        scene.textures = std::move(textures_);
        const uint32_t offset = static_cast<uint32_t>(opaque.vertices.size());
        scene.vertices = std::move(opaque.vertices);
        scene.vertices.insert(scene.vertices.end(), transparent.vertices.begin(),
                              transparent.vertices.end());
        scene.draws = std::move(opaque.draws);
        for (PreviewDraw draw : transparent.draws) {
            draw.first += offset;
            scene.draws.push_back(draw);
        }
        if (scene.vertices.empty()) fail("model contains no triangles");
        normalize(scene);
        return scene;
    }

  private:
    GltfData data_;
    std::vector<PreviewMaterial> materials_;
    std::vector<PreviewTexture> textures_;
    std::map<int, int> image_cache_;  // glTF image index -> scene texture or -1
    uint64_t texture_pixels_ = 0;
    std::vector<Mat4> worlds_;
    std::map<int, JointSet> skin_cache_;  // mesh node index -> joint matrices
    uint64_t expanded_vertices_ = 0;
    std::vector<char> visited_;  // a node draws once, however often listed
    int default_material_ = -1;

    // -- textures ------------------------------------------------------------

    int decode_image(int image_index) {
        const auto cached = image_cache_.find(image_index);
        if (cached != image_cache_.end()) return cached->second;
        int result = -1;
        const auto& images = data_.array_or_empty("images");
        if (image_index >= 0 && image_index < static_cast<int>(images.size())) {
            const JsonValue& image = images[image_index];
            const JsonValue* mime = field(image, "mimeType");
            const int view = index_field(image, "bufferView");
            // Only embedded PNG is decoded. JPEG (and external uri images)
            // fall back to the material's base colour.
            if (view >= 0 && (!mime || (mime->is_string() && mime->s == "image/png"))) {
                try {
                    const auto [offset, length] = data_.buffer_view_range(view);
                    if (auto texture = decode_png(data_.bin + offset, length)) {
                        const uint64_t pixels =
                            static_cast<uint64_t>(texture->width) * texture->height;
                        if (texture_pixels_ + pixels <= kMaxTotalTexturePixels) {
                            texture_pixels_ += pixels;
                            result = static_cast<int>(textures_.size());
                            textures_.push_back(std::move(*texture));
                        }
                    }
                } catch (const std::runtime_error&) {
                    result = -1;  // corrupt image: soft-fail like a decode error
                }
            }
        }
        image_cache_[image_index] = result;
        return result;
    }

    int texture_from_gltf_texture(int texture_index) {
        const auto& textures = data_.array_or_empty("textures");
        if (texture_index < 0 || texture_index >= static_cast<int>(textures.size())) return -1;
        return decode_image(index_field(textures[texture_index], "source"));
    }

    int material_texture(const JsonValue& material, const JsonValue* extras) {
        const JsonValue* pbr = field(material, "pbrMetallicRoughness");
        const JsonValue* base_color_texture =
            pbr && pbr->is_object() ? field(*pbr, "baseColorTexture") : nullptr;
        if (base_color_texture && base_color_texture->is_object())
            return texture_from_gltf_texture(index_field(*base_color_texture, "index"));
        // extras.tex without a baseColorTexture: match a texture/image name,
        // or take the model's only texture. Ambiguous -> no texture.
        const JsonValue* tex = extras ? field(*extras, "tex") : nullptr;
        if (!truthy(tex)) return -1;
        const auto& textures = data_.array_or_empty("textures");
        if (tex->is_string()) {
            const auto& images = data_.array_or_empty("images");
            for (int i = 0; i < static_cast<int>(textures.size()); ++i) {
                const JsonValue* name = field(textures[i], "name");
                if (name && name->is_string() && name->s == tex->s)
                    return texture_from_gltf_texture(i);
                const int source = index_field(textures[i], "source");
                if (source >= 0 && source < static_cast<int>(images.size())) {
                    const JsonValue* image_name = field(images[source], "name");
                    if (image_name && image_name->is_string() && image_name->s == tex->s)
                        return texture_from_gltf_texture(i);
                }
            }
        }
        if (textures.size() == 1) return texture_from_gltf_texture(0);
        return -1;
    }

    // -- materials -------------------------------------------------------------

    void build_materials() {
        const auto& materials = data_.array_or_empty("materials");
        if (materials.size() > kMaxMaterials) fail("too many materials");
        for (const JsonValue& material : materials) {
            PreviewMaterial out;
            const JsonValue* extras = field(material, "extras");
            if (extras && !extras->is_object()) extras = nullptr;
            const JsonValue* pbr = field(material, "pbrMetallicRoughness");

            // base: extras hex (sRGB) wins; else baseColorFactor, which glTF
            // already stores linear. Alpha rides along in the factor.
            float factor[4] = {1, 1, 1, 1};
            if (pbr && pbr->is_object()) {
                if (const std::vector<JsonValue>* f = array_field(*pbr, "baseColorFactor")) {
                    for (size_t i = 0; i < std::min<size_t>(f->size(), 4); ++i)
                        if ((*f)[i].is_number() && std::isfinite((*f)[i].n))
                            factor[i] = std::clamp(static_cast<float>((*f)[i].n), 0.0f, 64.0f);
                }
            }
            out.base[0] = factor[0];
            out.base[1] = factor[1];
            out.base[2] = factor[2];
            out.alpha = std::clamp(factor[3], 0.0f, 1.0f);
            if (extras) {
                parse_hex_color(field(*extras, "base"), out.base);
                if (const JsonValue* alpha = field(*extras, "alpha");
                    alpha && alpha->is_number() && std::isfinite(alpha->n))
                    out.alpha = std::clamp(static_cast<float>(alpha->n), 0.0f, 1.0f);
            }
            // shade defaults to base (banko.js: e.shade || e.base); the tint
            // ratio shade/base is what the shader applies, texture or not.
            out.shade[0] = out.base[0];
            out.shade[1] = out.base[1];
            out.shade[2] = out.base[2];
            if (extras) {
                parse_hex_color(field(*extras, "shade"), out.shade);
                out.has_line = parse_hex_color(field(*extras, "line"), out.line);
                out.bias = std::clamp(static_cast<float>(number_field(*extras, "bias", 0)),
                                      -2.0f, 2.0f);
                out.rim = std::clamp(static_cast<float>(number_field(*extras, "rim", 0)),
                                     0.0f, 4.0f);
                out.line_width = std::clamp(
                    static_cast<float>(number_field(*extras, "lw", 1)), 0.0f, 16.0f);
                out.flat = truthy(field(*extras, "flat"));
                out.crystal = truthy(field(*extras, "crystal"));
                out.double_sided = truthy(field(*extras, "double"));
                // extras.shadow (shadow-map receive) has no PreviewMaterial
                // field: the preview shading mirror excludes RECV.
            }
            if (truthy(field(material, "doubleSided"))) out.double_sided = true;
            // Face material: procedural SDF features (face_feature.h) redraw
            // the painted eyes/nose/mouth on this material when enabled.
            const JsonValue* mat_name = field(material, "name");
            const JsonValue* tex_name = extras ? field(*extras, "tex") : nullptr;
            out.face = (mat_name && mat_name->is_string() && mat_name->s == "face")
                    || (tex_name && tex_name->is_string() && tex_name->s == "face");
            // Glasses frame/lens: moved by the yaw cheat that keeps them
            // on the SDF eyes (face_feature.h). Name-based like the face.
            out.glasses = mat_name && mat_name->is_string()
                       && (mat_name->s == "glasses" || mat_name->s == "lens");
            // Hair material: strand groove shading while the SDF face
            // is on. "hairin" (inner hair, no UVs) is excluded.
            out.hair = (mat_name && mat_name->is_string() && mat_name->s == "hair")
                    || (tex_name && tex_name->is_string() && tex_name->s == "hair");
            // Skin material: SSS + procedural skin texture in the
            // quality pass (preview_shading.h). The face material is
            // skin too; the plain "skin" material (neck/hands/legs,
            // no UVs on Banko v5) is why the procedural texture is
            // evaluated in model space, not UV space.
            out.skin = out.face
                    || (mat_name && mat_name->is_string() && mat_name->s == "skin")
                    || (tex_name && tex_name->is_string() && tex_name->s == "skin");
            const JsonValue* alpha_mode = field(material, "alphaMode");
            const bool blend = alpha_mode && alpha_mode->is_string() && alpha_mode->s == "BLEND";
            // alphaMode MASK (cutout) is treated as opaque; alphaTest is not
            // modelled in PreviewMaterial.
            out.transparent = blend || out.alpha < 1.0f;
            out.texture = material_texture(material, extras);
            materials_.push_back(out);
        }
    }

    int material_index(const JsonValue& primitive) {
        const int index = index_field(primitive, "material");
        if (index < 0) {
            if (default_material_ < 0) {
                default_material_ = static_cast<int>(materials_.size());
                materials_.push_back(PreviewMaterial{});
            }
            return default_material_;
        }
        if (index >= static_cast<int>(materials_.size())) fail("material index out of range");
        return index;
    }

    // -- node hierarchy ----------------------------------------------------------

    void compute_world_matrices() {
        const auto& nodes = data_.array_or_empty("nodes");
        if (nodes.size() > kMaxNodes) fail("too many nodes");
        std::vector<int> parent(nodes.size(), -1);
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
            if (const std::vector<JsonValue>* children = array_field(nodes[i], "children")) {
                for (const JsonValue& child : *children) {
                    if (!child.is_number() || child.n < 0 ||
                        child.n >= static_cast<double>(nodes.size()) ||
                        std::floor(child.n) != child.n)
                        fail("node child index out of range");
                    const int c = static_cast<int>(child.n);
                    if (parent[c] < 0) parent[c] = i;  // first parent wins
                }
            }
        }
        worlds_.assign(nodes.size(), Mat4{});
        std::vector<char> state(nodes.size(), 0);  // 0 todo, 1 visiting, 2 done
        // Iterative walk up each parent chain (chains can be long).
        std::vector<int> chain;
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
            if (state[i] == 2) continue;
            chain.clear();
            int node = i;
            while (node >= 0 && state[node] == 0) {
                if (static_cast<int>(chain.size()) > kMaxNodeDepth) fail("node hierarchy too deep");
                state[node] = 1;
                chain.push_back(node);
                node = parent[node];
            }
            if (node >= 0 && state[node] == 1) fail("node hierarchy has a cycle");
            for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
                const Mat4 local = node_local_matrix(nodes[*it]);
                worlds_[*it] = parent[*it] >= 0 ? multiply(worlds_[parent[*it]], local) : local;
                state[*it] = 2;
            }
        }
    }

    std::vector<int> scene_roots() {
        const auto& nodes = data_.array_or_empty("nodes");
        const auto& scenes = data_.array_or_empty("scenes");
        std::vector<int> roots;
        if (!scenes.empty()) {
            const int scene_index = std::max(0, index_field(data_.root, "scene"));
            if (scene_index >= static_cast<int>(scenes.size())) fail("scene index out of range");
            if (const std::vector<JsonValue>* scene_nodes =
                    array_field(scenes[scene_index], "nodes")) {
                for (const JsonValue& node : *scene_nodes) {
                    if (!node.is_number() || node.n < 0 ||
                        node.n >= static_cast<double>(nodes.size()) ||
                        std::floor(node.n) != node.n)
                        fail("scene node index out of range");
                    roots.push_back(static_cast<int>(node.n));
                }
            }
            return roots;
        }
        // No scenes: every parentless node is a root.
        std::vector<char> is_child(nodes.size(), 0);
        for (const JsonValue& node : nodes) {
            if (const std::vector<JsonValue>* children = array_field(node, "children"))
                for (const JsonValue& child : *children)
                    if (child.is_number() && child.n >= 0 &&
                        child.n < static_cast<double>(nodes.size()))
                        is_child[static_cast<int>(child.n)] = 1;
        }
        for (int i = 0; i < static_cast<int>(nodes.size()); ++i)
            if (!is_child[i]) roots.push_back(i);
        return roots;
    }

    // -- skinning ----------------------------------------------------------------

    const JointSet& joint_set(int node_index, int skin_index) {
        const auto cached = skin_cache_.find(node_index);
        if (cached != skin_cache_.end()) return cached->second;
        const auto& skins = data_.array_or_empty("skins");
        if (skin_index < 0 || skin_index >= static_cast<int>(skins.size()))
            fail("skin index out of range");
        const JsonValue& skin = skins[skin_index];
        const std::vector<JsonValue>* joints = array_field(skin, "joints");
        if (!joints || joints->empty() || joints->size() > kMaxJoints)
            fail("skin has no usable joints");
        std::optional<AccessorInfo> inverse_bind;
        const int ibm_index = index_field(skin, "inverseBindMatrices");
        if (ibm_index >= 0) {
            inverse_bind = data_.accessor(ibm_index);
            if (inverse_bind->components != 16 || inverse_bind->count < joints->size())
                fail("inverseBindMatrices does not match the joint count");
        }
        JointSet set;
        const auto& nodes = data_.array_or_empty("nodes");
        for (size_t j = 0; j < joints->size(); ++j) {
            const JsonValue& joint = (*joints)[j];
            if (!joint.is_number() || joint.n < 0 ||
                joint.n >= static_cast<double>(nodes.size()) || std::floor(joint.n) != joint.n)
                fail("skin joint node index out of range");
            Mat4 ibm;
            if (inverse_bind) {
                for (int i = 0; i < 16; ++i)
                    ibm.m[i] = data_.read_float(*inverse_bind, static_cast<uint32_t>(j), i);
            }
            // Rest pose: joint matrix = joint node world * inverse bind.
            // (The mesh node's own transform is not applied to skinned
            // vertices, per glTF; the reference models keep it identity.)
            Mat4 matrix = multiply(worlds_[static_cast<int>(joint.n)], ibm);
            set.normals.push_back(normal_matrix(matrix));
            set.matrices.push_back(matrix);
        }
        return skin_cache_.emplace(node_index, std::move(set)).first->second;
    }

    // -- primitives ----------------------------------------------------------------

    std::optional<AccessorInfo> attribute(const JsonValue& primitive, const char* name,
                                          int min_components, uint32_t expected_count) {
        const JsonValue* attributes = field(primitive, "attributes");
        if (!attributes || !attributes->is_object()) return std::nullopt;
        const int index = index_field(*attributes, name);
        if (index < 0) return std::nullopt;
        AccessorInfo info = data_.accessor(index);
        if (info.components < min_components)
            fail(std::string("attribute ") + name + " has too few components");
        if (expected_count != 0 && info.count != expected_count)
            fail(std::string("attribute ") + name + " count does not match POSITION");
        return info;
    }

    void visit_node(int node_index, int depth, DrawAccumulator& opaque,
                    DrawAccumulator& transparent) {
        if (depth > kMaxNodeDepth) fail("node hierarchy too deep");
        if (visited_[node_index]) return;
        visited_[node_index] = 1;
        const auto& nodes = data_.array_or_empty("nodes");
        const JsonValue& node = nodes[node_index];
        const int mesh_index = index_field(node, "mesh");
        if (mesh_index >= 0) {
            const auto& meshes = data_.array_or_empty("meshes");
            if (mesh_index >= static_cast<int>(meshes.size())) fail("mesh index out of range");
            const int skin_index = index_field(node, "skin");
            const JointSet* joints =
                skin_index >= 0 ? &joint_set(node_index, skin_index) : nullptr;
            if (const std::vector<JsonValue>* primitives =
                    array_field(meshes[mesh_index], "primitives")) {
                for (const JsonValue& primitive : *primitives)
                    emit_primitive(primitive, node_index, joints, opaque, transparent);
            }
        }
        if (const std::vector<JsonValue>* children = array_field(node, "children")) {
            for (const JsonValue& child : *children)
                visit_node(static_cast<int>(child.n), depth + 1, opaque, transparent);
        }
    }

    void emit_primitive(const JsonValue& primitive, int node_index, const JointSet* joints,
                        DrawAccumulator& opaque, DrawAccumulator& transparent) {
        const int mode = static_cast<int>(number_field(primitive, "mode", 4));
        if (mode != 4 && mode != 5 && mode != 6) return;  // points/lines: not preview geometry
        const auto position = attribute(primitive, "POSITION", 3, 0);
        if (!position) return;
        const uint32_t vertex_count = position->count;
        const auto normal = attribute(primitive, "NORMAL", 3, vertex_count);
        const auto color = attribute(primitive, "COLOR_0", 3, vertex_count);
        const auto uv = attribute(primitive, "TEXCOORD_0", 2, vertex_count);
        const auto outline = attribute(primitive, "_OUTLINE", 3, vertex_count);
        const auto joint_attr = attribute(primitive, "JOINTS_0", 4, vertex_count);
        const auto weight_attr = attribute(primitive, "WEIGHTS_0", 4, vertex_count);
        const bool skinned = joints && joint_attr && weight_attr;

        std::optional<AccessorInfo> indices;
        const int index_accessor = index_field(primitive, "indices");
        if (index_accessor >= 0) {
            indices = data_.accessor(index_accessor);
            if (indices->components != 1) fail("index accessor must be SCALAR");
        }
        const uint32_t sequence_count = indices ? indices->count : vertex_count;
        // Triangle count after strip/fan expansion.
        const uint64_t triangles =
            mode == 4 ? sequence_count / 3 : (sequence_count >= 3 ? sequence_count - 2 : 0);
        if (triangles == 0) return;
        expanded_vertices_ += triangles * 3;
        if (expanded_vertices_ > kMaxExpandedVertices) fail("model has too many vertices");

        const int material = material_index(primitive);
        DrawAccumulator& target = materials_[material].transparent ? transparent : opaque;
        PreviewDraw draw;
        draw.first = static_cast<uint32_t>(target.vertices.size());
        draw.count = static_cast<uint32_t>(triangles * 3);
        draw.material = material;
        target.draws.push_back(draw);

        const Mat4& world = worlds_[node_index];
        const std::array<float, 9> world_normal = normal_matrix(world);

        auto sequence_at = [&](uint32_t i) -> uint32_t {
            const uint32_t source = indices ? data_.read_uint(*indices, i, 0) : i;
            if (source >= vertex_count) fail("vertex index out of range");
            return source;
        };
        auto emit_vertex = [&](uint32_t source) {
            PreviewVertex vertex;
            float pos[3], nrm[3] = {0, 0, 0}, out_dir[3] = {0, 0, 0};
            for (int i = 0; i < 3; ++i) pos[i] = data_.read_float(*position, source, i);
            if (!std::isfinite(pos[0]) || !std::isfinite(pos[1]) || !std::isfinite(pos[2]))
                fail("vertex position is not finite");
            if (normal)
                for (int i = 0; i < 3; ++i) nrm[i] = data_.read_float(*normal, source, i);
            if (outline)
                for (int i = 0; i < 3; ++i) out_dir[i] = data_.read_float(*outline, source, i);
            if (color) {
                for (int i = 0; i < 3; ++i) vertex.color[i] = data_.read_float(*color, source, i);
                vertex.color[3] =
                    color->components >= 4 ? data_.read_float(*color, source, 3) : 1.0f;
            }
            if (uv)
                for (int i = 0; i < 2; ++i) vertex.uv[i] = data_.read_float(*uv, source, i);

            std::array<float, 3> p{}, n{}, o{};
            bool transformed = false;
            if (skinned) {
                float weights[4];
                uint32_t joint_ids[4];
                float total = 0;
                for (int i = 0; i < 4; ++i) {
                    weights[i] = std::max(0.0f, data_.read_float(*weight_attr, source, i));
                    joint_ids[i] = data_.read_uint(*joint_attr, source, i);
                    if (joint_ids[i] < joints->matrices.size()) total += weights[i];
                }
                if (total > 1e-6f) {
                    transformed = true;
                    for (int i = 0; i < 4; ++i) {
                        if (weights[i] == 0 || joint_ids[i] >= joints->matrices.size()) continue;
                        const float w = weights[i] / total;
                        const auto jp = transform_point(joints->matrices[joint_ids[i]], pos);
                        const auto jn = transform_dir(joints->normals[joint_ids[i]], nrm);
                        const auto jo = transform_dir(joints->normals[joint_ids[i]], out_dir);
                        for (int k = 0; k < 3; ++k) {
                            p[k] += w * jp[k];
                            n[k] += w * jn[k];
                            o[k] += w * jo[k];
                        }
                    }
                }
                // Zero total weight: fall through to the node transform
                // rather than collapsing the vertex to the origin.
            }
            if (!transformed) {
                p = transform_point(world, pos);
                n = transform_dir(world_normal, nrm);
                o = transform_dir(world_normal, out_dir);
            }
            for (int i = 0; i < 3; ++i) {
                vertex.position[i] = p[i];
                vertex.normal[i] = n[i];
                // _OUTLINE absent: the outline direction is the normal.
                vertex.outline[i] = outline ? o[i] : n[i];
            }
            target.vertices.push_back(vertex);
        };

        for (uint64_t t = 0; t < triangles; ++t) {
            uint32_t corner[3];
            if (mode == 4) {
                corner[0] = sequence_at(static_cast<uint32_t>(t * 3));
                corner[1] = sequence_at(static_cast<uint32_t>(t * 3 + 1));
                corner[2] = sequence_at(static_cast<uint32_t>(t * 3 + 2));
            } else if (mode == 5) {  // TRIANGLE_STRIP, alternating winding
                const uint32_t i = static_cast<uint32_t>(t);
                corner[0] = sequence_at(i + (t % 2));
                corner[1] = sequence_at(i + 1 - (t % 2));
                corner[2] = sequence_at(i + 2);
            } else {  // TRIANGLE_FAN
                const uint32_t i = static_cast<uint32_t>(t);
                corner[0] = sequence_at(0);
                corner[1] = sequence_at(i + 1);
                corner[2] = sequence_at(i + 2);
            }
            const size_t base = target.vertices.size();
            for (const uint32_t source : corner) emit_vertex(source);
            if (!normal) {
                // Flat face normal from the transformed positions.
                const float* a = target.vertices[base].position;
                const float* b = target.vertices[base + 1].position;
                const float* c = target.vertices[base + 2].position;
                const float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]};
                const float v[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
                const float face[3] = {u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2],
                                       u[0] * v[1] - u[1] * v[0]};
                for (size_t i = base; i < base + 3; ++i) {
                    for (int k = 0; k < 3; ++k) {
                        target.vertices[i].normal[k] = face[k];
                        if (!outline) target.vertices[i].outline[k] = face[k];
                    }
                }
            }
        }
    }

    // -- normalization -------------------------------------------------------------

    static void normalize(PreviewScene& scene) {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        for (const PreviewVertex& vertex : scene.vertices) {
            for (int i = 0; i < 3; ++i) {
                lo[i] = std::min(lo[i], vertex.position[i]);
                hi[i] = std::max(hi[i], vertex.position[i]);
            }
        }
        const float height = hi[1] - lo[1];
        // A flat model has no height to normalize by; fall back to its
        // largest horizontal extent so it still frames sensibly.
        const float basis = height > 1e-9f ? height : std::max(hi[0] - lo[0], hi[2] - lo[2]);
        if (!(basis > 1e-9f) || !std::isfinite(basis)) fail("model bounds are degenerate");
        scene.model_height = basis;
        const float scale = 1.0f / basis;
        const float centre_x = (lo[0] + hi[0]) * 0.5f;
        const float centre_z = (lo[2] + hi[2]) * 0.5f;
        float radius = 0;
        for (PreviewVertex& vertex : scene.vertices) {
            vertex.position[0] = (vertex.position[0] - centre_x) * scale;
            vertex.position[1] = (vertex.position[1] - lo[1]) * scale;
            vertex.position[2] = (vertex.position[2] - centre_z) * scale;
            const float dx = vertex.position[0];
            const float dy = vertex.position[1] - 0.5f;
            const float dz = vertex.position[2];
            radius = std::max(radius, std::sqrt(dx * dx + dy * dy + dz * dz));
            // Directions are rotation-only: normalization does not touch
            // them beyond making them unit.
            auto unit = [](float v[3], const float fallback[3]) {
                const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
                if (len > 1e-12f && std::isfinite(len)) {
                    v[0] /= len;
                    v[1] /= len;
                    v[2] /= len;
                } else {
                    v[0] = fallback[0];
                    v[1] = fallback[1];
                    v[2] = fallback[2];
                }
            };
            const float up[3] = {0, 1, 0};
            unit(vertex.normal, up);
            unit(vertex.outline, vertex.normal);
        }
        scene.radius = radius;
        // Glasses cheat pivot from the glasses/lens bounds (see
        // preview_scene.h): centre x/y, z 18% from the temple-end back
        // toward the frame front, i.e. near the ear line.
        float glo[3] = {1e30f, 1e30f, 1e30f}, ghi[3] = {-1e30f, -1e30f, -1e30f};
        bool any_glasses = false;
        for (const PreviewDraw& draw : scene.draws) {
            if (draw.material < 0
                || draw.material >= static_cast<int>(scene.materials.size())
                || !scene.materials[static_cast<std::size_t>(draw.material)].glasses)
                continue;
            any_glasses = true;
            for (uint32_t i = draw.first; i < draw.first + draw.count; ++i) {
                const PreviewVertex& vertex = scene.vertices[i];
                for (int k = 0; k < 3; ++k) {
                    glo[k] = std::min(glo[k], vertex.position[k]);
                    ghi[k] = std::max(ghi[k], vertex.position[k]);
                }
            }
        }
        scene.has_glasses = any_glasses;
        if (any_glasses) {
            scene.glasses_pivot[0] = (glo[0] + ghi[0]) * 0.5f;
            scene.glasses_pivot[1] = (glo[1] + ghi[1]) * 0.5f;
            scene.glasses_pivot[2] = glo[2] + (ghi[2] - glo[2]) * 0.18f;
        }
    }
};

uint32_t read_le32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

} // namespace

PreviewScene load_glb_preview(const std::string& bytes) {
    if (bytes.size() > kMaxInputBytes) fail("file is too large");
    if (bytes.size() < 12) fail("file is too small to be a GLB");
    const uint8_t* data = reinterpret_cast<const uint8_t*>(bytes.data());
    if (read_le32(data) != 0x46546C67u) fail("not a GLB (bad magic)");       // "glTF"
    if (read_le32(data + 4) != 2) fail("only GLB version 2 is supported");
    const uint32_t declared = read_le32(data + 8);
    if (declared > bytes.size() || declared < 12) fail("GLB length field is invalid");

    std::string json_text;
    const uint8_t* bin = nullptr;
    size_t bin_size = 0;
    size_t pos = 12;
    bool first_chunk = true;
    while (pos + 8 <= declared) {
        const uint32_t length = read_le32(data + pos);
        const uint32_t type = read_le32(data + pos + 4);
        if (length > declared || pos + 8 + static_cast<size_t>(length) > declared)
            fail("GLB chunk overruns the file");
        const uint8_t* chunk = data + pos + 8;
        if (type == 0x4E4F534Au) {  // JSON
            if (!first_chunk || !json_text.empty()) fail("GLB JSON chunk is misplaced");
            json_text.assign(reinterpret_cast<const char*>(chunk), length);
        } else if (type == 0x004E4942u) {  // BIN\0
            if (bin) fail("GLB has two BIN chunks");
            bin = chunk;
            bin_size = length;
        }
        // Unknown chunks are skipped, per the glTF spec.
        first_chunk = false;
        pos += 8 + length;
    }
    if (json_text.empty()) fail("GLB has no JSON chunk");

    GltfData gltf;
    gltf.bin = bin;
    gltf.bin_size = bin_size;
    const ergo::common::jsonm::ParseLimits limits{64u << 20, 1u << 22, 64};
    if (!ergo::common::jsonm::parse(json_text, gltf.root, limits) || !gltf.root.is_object())
        fail("GLB JSON chunk does not parse");
    if (const std::vector<JsonValue>* buffers = array_field(gltf.root, "buffers")) {
        if (!buffers->empty()) {
            if (field((*buffers)[0], "uri")) fail("external buffers are unsupported");
            const double byte_length = number_field((*buffers)[0], "byteLength", 0);
            if (byte_length < 0 || byte_length > static_cast<double>(bin_size))
                fail("declared buffer is larger than the BIN chunk");
        }
    }
    return Loader(std::move(gltf)).run();
}

} // namespace ergo::studio::plugins::asset_import
