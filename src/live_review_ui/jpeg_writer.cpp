/// Baseline JPEG writer (ITU-T T.81): YCbCr 4:4:4, the Annex K tables, a separable float DCT.
#include "jpeg_writer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "jpeg_tables.h"

namespace ergo::live_review::jpeg {

namespace {

using Bytes = std::vector<std::uint8_t>;
using Block = std::array<float, 64>;

constexpr int kMaxSide = 65535;

/// Entropy-coded bits, most significant first, with 0xFF stuffed by 0x00 (T.81 F.1.2.3).
class BitWriter {
public:
    explicit BitWriter(Bytes& out) : out_(out) {}

    void put(std::uint32_t code, int length) {
        for (int i = length - 1; i >= 0; --i) {
            acc_ = static_cast<std::uint8_t>((acc_ << 1) | ((code >> i) & 1u));
            if (++count_ == 8) flush_byte();
        }
    }

    /// Pads the last byte with 1 bits.
    void finish() {
        while (count_ != 0) put(1u, 1);
    }

private:
    void flush_byte() {
        out_.push_back(acc_);
        if (acc_ == 0xFF) out_.push_back(0x00);
        acc_   = 0;
        count_ = 0;
    }

    Bytes&       out_;
    std::uint8_t acc_   = 0;
    int          count_ = 0;
};

/// Code and length of each symbol (T.81 Annex C).
struct HuffmanCodes {
    std::array<std::uint16_t, 256> code{};
    std::array<std::uint8_t, 256>  length{};
};

template <std::size_t N>
HuffmanCodes build_codes(const HuffmanSpec<N>& spec) {
    HuffmanCodes out;
    std::uint32_t code = 0;
    std::size_t   k    = 0;
    for (int len = 1; len <= 16; ++len) {
        for (int i = 0; i < spec.bits[static_cast<std::size_t>(len - 1)]; ++i) {
            const std::uint8_t symbol = spec.values[k++];
            out.code[symbol]   = static_cast<std::uint16_t>(code);
            out.length[symbol] = static_cast<std::uint8_t>(len);
            ++code;
        }
        code <<= 1;
    }
    return out;
}

/// The IJG scaling of a quality 1..100 to a percentage of the Annex K tables, in natural order.
std::array<std::uint8_t, 64> scaled_table(const std::array<std::uint8_t, 64>& base, int quality) {
    const int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    std::array<std::uint8_t, 64> out{};
    for (std::size_t i = 0; i < 64; ++i) {
        out[i] = static_cast<std::uint8_t>(std::clamp((base[i] * scale + 50) / 100, 1, 255));
    }
    return out;
}

/// cos_table[u][x] = C(u)/2 · cos((2x+1)uπ/16), so F = T · f · Tᵀ is the 2-D DCT of T.81 A.3.3.
std::array<std::array<float, 8>, 8> make_cos_table() {
    std::array<std::array<float, 8>, 8> t{};
    const double pi = std::acos(-1.0);
    for (int u = 0; u < 8; ++u) {
        const double cu = u == 0 ? std::sqrt(0.5) : 1.0;
        for (int x = 0; x < 8; ++x) {
            t[static_cast<std::size_t>(u)][static_cast<std::size_t>(x)] =
                static_cast<float>(cu / 2.0 * std::cos((2.0 * x + 1.0) * u * pi / 16.0));
        }
    }
    return t;
}

Block forward_dct(const Block& f, const std::array<std::array<float, 8>, 8>& t) {
    Block rows{};  // rows[y][u] = Σx f[y][x]·t[u][x]
    for (std::size_t y = 0; y < 8; ++y) {
        for (std::size_t u = 0; u < 8; ++u) {
            float s = 0.0f;
            for (std::size_t x = 0; x < 8; ++x) s += f[y * 8 + x] * t[u][x];
            rows[y * 8 + u] = s;
        }
    }
    Block out{};  // out[v][u] = Σy rows[y][u]·t[v][y]
    for (std::size_t v = 0; v < 8; ++v) {
        for (std::size_t u = 0; u < 8; ++u) {
            float s = 0.0f;
            for (std::size_t y = 0; y < 8; ++y) s += rows[y * 8 + u] * t[v][y];
            out[v * 8 + u] = s;
        }
    }
    return out;
}

/// Bits needed for |v| (the SSSS category of T.81 F.1.2.1).
int category(int v) {
    int a = v < 0 ? -v : v;
    int n = 0;
    while (a != 0) {
        a >>= 1;
        ++n;
    }
    return n;
}

/// The category's extra bits: v itself, or v − 1 in that many bits when negative (T.81 F.1.2.1).
void put_value(BitWriter& bits, int v, int size) {
    if (size == 0) return;
    const int raw = v < 0 ? v - 1 : v;
    bits.put(static_cast<std::uint32_t>(raw) & ((1u << size) - 1u), size);
}

struct Component {
    const std::array<std::uint8_t, 64>* quant;
    const HuffmanCodes*                 dc;
    const HuffmanCodes*                 ac;
    int                                 previous_dc = 0;
};

void encode_block(BitWriter& bits, const Block& coefficients, Component& c) {
    std::array<int, 64> q{};
    for (std::size_t i = 0; i < 64; ++i) {
        const std::size_t natural = kZigzag[i];
        q[i] = static_cast<int>(std::lround(coefficients[natural] / static_cast<float>((*c.quant)[natural])));
    }
    const int diff = q[0] - c.previous_dc;
    c.previous_dc  = q[0];
    const int dc_size = category(diff);
    bits.put(c.dc->code[static_cast<std::size_t>(dc_size)], c.dc->length[static_cast<std::size_t>(dc_size)]);
    put_value(bits, diff, dc_size);

    int run = 0;
    for (std::size_t i = 1; i < 64; ++i) {
        if (q[i] == 0) {
            ++run;
            continue;
        }
        while (run > 15) {  // ZRL: sixteen zeros
            bits.put(c.ac->code[0xF0], c.ac->length[0xF0]);
            run -= 16;
        }
        const int size = category(q[i]);
        const auto symbol = static_cast<std::size_t>((run << 4) | size);
        bits.put(c.ac->code[symbol], c.ac->length[symbol]);
        put_value(bits, q[i], size);
        run = 0;
    }
    if (run > 0) bits.put(c.ac->code[0x00], c.ac->length[0x00]);  // EOB
}

void put16(Bytes& out, int v) {
    out.push_back(static_cast<std::uint8_t>((v >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

void put_marker(Bytes& out, std::uint8_t marker, int payload_length) {
    out.push_back(0xFF);
    out.push_back(marker);
    put16(out, payload_length + 2);
}

template <std::size_t N>
void put_huffman(Bytes& out, std::uint8_t table_class_and_id, const HuffmanSpec<N>& spec) {
    out.push_back(table_class_and_id);
    out.insert(out.end(), spec.bits.begin(), spec.bits.end());
    out.insert(out.end(), spec.values.begin(), spec.values.end());
}

void write_headers(Bytes& out, int width, int height, const std::array<std::uint8_t, 64>& luma,
                   const std::array<std::uint8_t, 64>& chroma) {
    out.push_back(0xFF);
    out.push_back(0xD8);  // SOI
    put_marker(out, 0xE0, 14);  // APP0 JFIF 1.1, no density, no thumbnail
    for (std::uint8_t b : {'J', 'F', 'I', 'F', '\0'}) out.push_back(b);
    for (std::uint8_t b : {1, 1, 0, 0, 1, 0, 1, 0, 0}) out.push_back(b);

    put_marker(out, 0xDB, 2 * 65);  // DQT, 8-bit, zigzag order
    out.push_back(0x00);
    for (std::uint8_t natural : kZigzag) out.push_back(luma[natural]);
    out.push_back(0x01);
    for (std::uint8_t natural : kZigzag) out.push_back(chroma[natural]);

    put_marker(out, 0xC0, 15);  // SOF0: 8-bit, 3 components, no subsampling
    out.push_back(8);
    put16(out, height);
    put16(out, width);
    out.push_back(3);
    for (std::uint8_t b : {1, 0x11, 0, 2, 0x11, 1, 3, 0x11, 1}) out.push_back(b);

    const int dht = 2 * (17 + 12) + 2 * (17 + 162);
    put_marker(out, 0xC4, dht);
    put_huffman(out, 0x00, kDcLuma);
    put_huffman(out, 0x10, kAcLuma);
    put_huffman(out, 0x01, kDcChroma);
    put_huffman(out, 0x11, kAcChroma);

    put_marker(out, 0xDA, 10);  // SOS: all 3 components, full spectral range
    out.push_back(3);
    for (std::uint8_t b : {1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0}) out.push_back(b);
}

/// The 8×8 Y, Cb and Cr blocks (level-shifted by −128) at block (bx, by); the edge pixels repeat outside.
void load_blocks(const std::vector<std::uint8_t>& rgba, int width, int height, int bx, int by,
                 std::array<Block, 3>& out) {
    for (int y = 0; y < 8; ++y) {
        const int sy = std::min(by * 8 + y, height - 1);
        for (int x = 0; x < 8; ++x) {
            const int         sx = std::min(bx * 8 + x, width - 1);
            const std::size_t p  = (static_cast<std::size_t>(sy) * static_cast<std::size_t>(width) +
                                   static_cast<std::size_t>(sx)) * 4;
            const float r = rgba[p], g = rgba[p + 1], b = rgba[p + 2];
            const auto  i = static_cast<std::size_t>(y * 8 + x);
            out[0][i] = 0.299f * r + 0.587f * g + 0.114f * b - 128.0f;
            out[1][i] = -0.168736f * r - 0.331264f * g + 0.5f * b;
            out[2][i] = 0.5f * r - 0.418688f * g - 0.081312f * b;
        }
    }
}

} // namespace

std::optional<Bytes> encode_baseline(int width, int height, const std::vector<std::uint8_t>& rgba, int quality) {
    if (width <= 0 || height <= 0 || width > kMaxSide || height > kMaxSide ||
        rgba.size() != static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4) {
        return std::nullopt;
    }
    const int  q      = std::clamp(quality, 1, 100);
    const auto luma   = scaled_table(kLumaQuant, q);
    const auto chroma = scaled_table(kChromaQuant, q);
    const auto dc_luma = build_codes(kDcLuma), ac_luma = build_codes(kAcLuma);
    const auto dc_chroma = build_codes(kDcChroma), ac_chroma = build_codes(kAcChroma);
    const auto cos_table = make_cos_table();

    Bytes out;
    write_headers(out, width, height, luma, chroma);
    std::array<Component, 3> components{Component{&luma, &dc_luma, &ac_luma},
                                        Component{&chroma, &dc_chroma, &ac_chroma},
                                        Component{&chroma, &dc_chroma, &ac_chroma}};
    BitWriter bits(out);
    std::array<Block, 3> blocks{};
    const int blocks_x = (width + 7) / 8, blocks_y = (height + 7) / 8;
    for (int by = 0; by < blocks_y; ++by) {
        for (int bx = 0; bx < blocks_x; ++bx) {
            load_blocks(rgba, width, height, bx, by, blocks);
            for (std::size_t c = 0; c < 3; ++c) encode_block(bits, forward_dct(blocks[c], cos_table), components[c]);
        }
    }
    bits.finish();
    out.push_back(0xFF);
    out.push_back(0xD9);  // EOI
    return out;
}

} // namespace ergo::live_review::jpeg
