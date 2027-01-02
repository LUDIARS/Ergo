#include "frame_png.h"

#include <algorithm>
#include <array>

namespace figure_stage {
namespace {

std::uint32_t crc(const std::string& s) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = 0xFFFFFFFFu;
    for (const unsigned char b : s) c = table[(c ^ b) & 255] ^ (c >> 8);
    return ~c;
}

void big(std::string& o, std::uint32_t v) { for (int s = 24; s >= 0; s -= 8) o += static_cast<char>(v >> s); }

void chunk(std::string& o, const char* type, const std::string& body) {
    big(o, static_cast<std::uint32_t>(body.size()));
    const std::string b = type + body;
    o += b;
    big(o, crc(b));
}

}  // namespace

std::string encode_png(const std::vector<std::uint8_t>& rgba, std::uint32_t w, std::uint32_t h) {
    std::string raw;
    raw.reserve((std::size_t(w) * 3 + 1) * h);
    for (std::uint32_t y = 0; y < h; ++y) {
        raw += '\0';
        for (std::uint32_t x = 0; x < w; ++x) raw.append(reinterpret_cast<const char*>(&rgba[(std::size_t(y) * w + x) * 4]), 3);
    }
    std::string z = "\x78\x01";
    std::uint32_t a = 1, b = 0;
    for (const unsigned char c : raw) { a = (a + c) % 65521; b = (b + a) % 65521; }
    for (std::size_t at = 0; at < raw.size();) {
        const std::size_t n = std::min<std::size_t>(65535, raw.size() - at);
        z += static_cast<char>(at + n == raw.size());
        for (const std::size_t v : {n, ~n}) { z += static_cast<char>(v & 255); z += static_cast<char>((v >> 8) & 255); }
        z.append(raw, at, n);
        at += n;
    }
    big(z, (b << 16) | a);
    std::string head;
    big(head, w);
    big(head, h);
    head += std::string("\x08\x02\0\0\0", 5);
    std::string o = "\x89PNG\r\n\x1a\n";
    chunk(o, "IHDR", head);
    chunk(o, "IDAT", z);
    chunk(o, "IEND", "");
    return o;
}

}  // namespace figure_stage
