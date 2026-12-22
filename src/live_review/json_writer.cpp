#include "json_writer.h"

#include <cmath>
#include <cstdio>

namespace ergo::live_review::detail {

void append_quoted(std::string_view text, std::string& out) {
    static const char kHex[] = "0123456789abcdef";
    out.push_back('"');
    for (const char c : text) {
        const auto u = static_cast<unsigned char>(c);
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (u < 0x20) {
                out += "\\u00";
                out.push_back(kHex[u >> 4]);
                out.push_back(kHex[u & 0x0f]);
            } else {
                out.push_back(c);
            }
        }
    }
    out.push_back('"');
}

void JsonWriter::before_value() {
    if (need_comma_) out_.push_back(',');
    need_comma_ = true;
}

void JsonWriter::begin_object() {
    before_value();
    out_.push_back('{');
    need_comma_ = false;
}

void JsonWriter::end_object() {
    out_.push_back('}');
    need_comma_ = true;
}

void JsonWriter::begin_array() {
    before_value();
    out_.push_back('[');
    need_comma_ = false;
}

void JsonWriter::end_array() {
    out_.push_back(']');
    need_comma_ = true;
}

void JsonWriter::key(std::string_view name) {
    before_value();
    append_quoted(name, out_);
    out_.push_back(':');
    need_comma_ = false;
}

void JsonWriter::string(std::string_view text) {
    before_value();
    append_quoted(text, out_);
}

void JsonWriter::integer(std::int64_t value) {
    before_value();
    out_ += std::to_string(value);
}

void JsonWriter::number(double value, int decimals) {
    before_value();
    if (!std::isfinite(value)) {
        out_.push_back('0');
        return;
    }
    char buf[64];
    const int n = std::snprintf(buf, sizeof(buf), "%.*f", decimals, value);
    if (n <= 0 || static_cast<std::size_t>(n) >= sizeof(buf)) {
        out_.push_back('0');
        return;
    }
    std::string s(buf, static_cast<std::size_t>(n));
    const auto dot = s.find('.');
    if (dot != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    out_ += s;
}

void JsonWriter::boolean(bool value) {
    before_value();
    out_ += value ? "true" : "false";
}

void JsonWriter::null() {
    before_value();
    out_ += "null";
}

void JsonWriter::raw(std::string_view json) {
    before_value();
    out_.append(json.data(), json.size());
}

} // namespace ergo::live_review::detail
