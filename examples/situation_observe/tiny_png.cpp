#include "tiny_png.h"

#include <algorithm>
#include <string_view>

namespace harbor_walk {

namespace {

void put_u32(std::string& out, std::uint32_t v) {
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<char>((v >> shift) & 0xFFu));
}

std::uint32_t crc32(std::string_view bytes) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const char c : bytes) {
        crc ^= static_cast<unsigned char>(c);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
    }
    return ~crc;
}

std::uint32_t adler32(std::string_view bytes) {
    std::uint32_t a = 1, b = 0;
    for (const char c : bytes) {
        a = (a + static_cast<unsigned char>(c)) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

void put_chunk(std::string& out, const char* type, const std::string& body) {
    put_u32(out, static_cast<std::uint32_t>(body.size()));
    const std::string typed = type + body;
    out += typed;
    put_u32(out, crc32(typed));
}

/// One stored deflate block inside a zlib stream. The pictures stay far below its 65535 bytes.
std::string zlib_stored(const std::string& raw) {
    std::string       out  = "\x78\x01\x01";
    const std::size_t size = raw.size();
    out.push_back(static_cast<char>(size & 0xFFu));
    out.push_back(static_cast<char>((size >> 8) & 0xFFu));
    out.push_back(static_cast<char>(~size & 0xFFu));
    out.push_back(static_cast<char>((~size >> 8) & 0xFFu));
    out += raw;
    put_u32(out, adler32(raw));
    return out;
}

} // namespace

void TinyImage::fill(int x0, int y0, int x1, int y1, std::uint8_t color) {
    for (int y = std::max(y0, 0); y < std::min(y1, kHeight); ++y) {
        for (int x = std::max(x0, 0); x < std::min(x1, kWidth); ++x) {
            pixels[static_cast<std::size_t>(y * kWidth + x)] = color;
        }
    }
}

std::string encode_png(const TinyImage& image) {
    std::string header;
    put_u32(header, TinyImage::kWidth);
    put_u32(header, TinyImage::kHeight);
    header += std::string("\x08\x03\x00\x00\x00", 5);   // 8 bits per pixel, palette
    std::string palette;
    for (const auto& color : image.palette) {
        for (const std::uint8_t part : color) palette.push_back(static_cast<char>(part));
    }
    std::string rows;
    for (int y = 0; y < TinyImage::kHeight; ++y) {
        rows.push_back('\0');   // no filter
        for (int x = 0; x < TinyImage::kWidth; ++x) {
            rows.push_back(static_cast<char>(image.pixels[static_cast<std::size_t>(y * TinyImage::kWidth + x)]));
        }
    }
    std::string out("\x89PNG\r\n\x1a\n", 8);
    put_chunk(out, "IHDR", header);
    put_chunk(out, "PLTE", palette);
    put_chunk(out, "IDAT", zlib_stored(rows));
    put_chunk(out, "IEND", "");
    return out;
}

} // namespace harbor_walk
