#include "json_text.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ergo::situation::detail {

namespace {

namespace jsonm = ::ergo::common::jsonm;

bool is_plain(const jsonm::JsonValue& value) { return !value.is_array() && !value.is_object(); }

bool is_plain_list(const jsonm::JsonValue& value) {
    if (!value.is_array() || !value.a) return false;
    for (const jsonm::JsonValue& item : *value.a) {
        if (!is_plain(item)) return false;
    }
    return true;
}

std::string scalar_text(const jsonm::JsonValue& value) {
    return value.is_number() ? number_text(value.n) : jsonm::serialize(value);
}

void append_line(const jsonm::JsonValue& value, const char* comma, const char* colon, std::string& out) {
    if (value.is_array()) {
        out += '[';
        bool first = true;
        if (value.a) {
            for (const jsonm::JsonValue& item : *value.a) {
                if (!first) out += comma;
                first = false;
                append_line(item, comma, colon, out);
            }
        }
        out += ']';
    } else if (value.is_object()) {
        out += '{';
        bool first = true;
        if (value.o) {
            for (const auto& [name, member] : *value.o) {
                if (!first) out += comma;
                first = false;
                out += jsonm::serialize(jsonm::JsonValue::make_string(name));
                out += colon;
                append_line(member, comma, colon, out);
            }
        }
        out += '}';
    } else {
        out += scalar_text(value);
    }
}

void append_pretty(const jsonm::JsonValue& value, std::size_t depth, std::string& out) {
    const bool empty_object = value.is_object() && (!value.o || value.o->empty());
    if (is_plain(value) || is_plain_list(value) || empty_object) {
        append_line(value, ", ", ": ", out);
        return;
    }
    const std::string inner((depth + 1) * 2, ' ');
    const std::string outer(depth * 2, ' ');
    bool              first = true;
    if (value.is_array()) {
        out += "[\n";
        if (value.a) {
            for (const jsonm::JsonValue& item : *value.a) {
                if (!first) out += ",\n";
                first = false;
                out += inner;
                append_pretty(item, depth + 1, out);
            }
        }
        out += "\n" + outer + "]";
        return;
    }
    out += "{\n";
    for (const auto& [name, member] : *value.o) {
        if (!first) out += ",\n";
        first = false;
        out += inner;
        out += jsonm::serialize(jsonm::JsonValue::make_string(name));
        out += ": ";
        append_pretty(member, depth + 1, out);
    }
    out += "\n" + outer + "}";
}

} // namespace

std::string number_text(double value) {
    if (!std::isfinite(value)) return "null";
    if (value == 0.0) return "0";   // also -0.0
    char buf[64];
    for (int digits = 15; digits <= 17; ++digits) {
        std::snprintf(buf, sizeof(buf), "%.*g", digits, value);
        if (std::strtod(buf, nullptr) == value) break;
    }
    return std::string(buf);
}

std::string json_line(const jsonm::JsonValue& value) {
    std::string out;
    append_line(value, ",", ":", out);
    return out;
}

std::string json_pretty(const jsonm::JsonValue& value) {
    std::string out;
    append_pretty(value, 0, out);
    out += '\n';
    return out;
}

} // namespace ergo::situation::detail
