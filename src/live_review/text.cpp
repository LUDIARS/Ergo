#include "text.h"

#include "ergo/common/json_min.h"

namespace ergo::live_review::detail {

namespace {

bool is_continuation(unsigned char c) { return (c & 0xC0) == 0x80; }

} // namespace

std::string truncate_utf8(std::string_view text, std::size_t max_chars) {
    std::size_t chars = 0;
    std::size_t i     = 0;
    while (i < text.size()) {
        if (chars == max_chars) break;
        ++i;
        while (i < text.size() && is_continuation(static_cast<unsigned char>(text[i]))) ++i;
        ++chars;
    }
    return std::string(text.substr(0, i));
}

std::string sanitize_note(std::string_view text, std::size_t max_chars) {
    std::string cleaned;
    cleaned.reserve(text.size());
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '\n' || u >= 0x20) {
            if (u != 0x7F) cleaned.push_back(c);
        }
    }
    return truncate_utf8(cleaned, max_chars);
}

std::string checked_attrs(std::string_view attrs, std::size_t max_bytes) {
    if (attrs.empty() || attrs.size() > max_bytes) return "{}";
    common::jsonm::ParseLimits limits;
    limits.max_input_bytes = max_bytes;
    limits.max_values      = 1024;
    limits.max_depth       = 16;
    common::jsonm::JsonValue value;
    if (!common::jsonm::parse(std::string(attrs), value, limits) || !value.is_object()) return "{}";
    return std::string(attrs);
}

std::string base64_encode(const std::vector<std::uint8_t>& bytes) {
    static const char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((bytes.size() + 2) / 3) * 4);
    std::size_t i = 0;
    for (; i + 3 <= bytes.size(); i += 3) {
        const std::uint32_t v = (std::uint32_t{bytes[i]} << 16) | (std::uint32_t{bytes[i + 1]} << 8) | bytes[i + 2];
        out.push_back(kTable[(v >> 18) & 63]);
        out.push_back(kTable[(v >> 12) & 63]);
        out.push_back(kTable[(v >> 6) & 63]);
        out.push_back(kTable[v & 63]);
    }
    const std::size_t rest = bytes.size() - i;
    if (rest == 1) {
        const std::uint32_t v = std::uint32_t{bytes[i]} << 16;
        out.push_back(kTable[(v >> 18) & 63]);
        out.push_back(kTable[(v >> 12) & 63]);
        out += "==";
    } else if (rest == 2) {
        const std::uint32_t v = (std::uint32_t{bytes[i]} << 16) | (std::uint32_t{bytes[i + 1]} << 8);
        out.push_back(kTable[(v >> 18) & 63]);
        out.push_back(kTable[(v >> 12) & 63]);
        out.push_back(kTable[(v >> 6) & 63]);
        out.push_back('=');
    }
    return out;
}

} // namespace ergo::live_review::detail
