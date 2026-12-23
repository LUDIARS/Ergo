#include "json_util.h"

#include <cmath>
#include <cstdio>

namespace ergo::situation::detail {

jsonm::ParseLimits small_document_limits(std::size_t max_bytes) {
    jsonm::ParseLimits limits;
    limits.max_input_bytes = max_bytes;
    limits.max_values      = 65536;
    limits.max_depth       = 32;
    return limits;
}

bool parse_object(std::string_view text, std::size_t max_bytes, jsonm::JsonValue& out) {
    if (text.size() > max_bytes) return false;
    if (!jsonm::parse(std::string(text), out, small_document_limits(max_bytes))) return false;
    return out.is_object();
}

bool value_from_json(const jsonm::JsonValue& v, Value& out) {
    if (v.is_bool()) {
        out = Value::boolean(v.b);
        return true;
    }
    if (v.is_number()) {
        if (!std::isfinite(v.n)) return false;
        out = Value::number(v.n);
        return true;
    }
    if (v.is_string()) {
        out = Value::text(v.s);
        return true;
    }
    return false;
}

jsonm::JsonValue value_to_json(const Value& v) {
    switch (v.type) {
        case ValueType::Bool:   return jsonm::JsonValue::make_bool(v.b);
        case ValueType::Number: return jsonm::JsonValue::make_number(v.n);
        case ValueType::String: return jsonm::JsonValue::make_string(v.s);
    }
    return jsonm::JsonValue::make_null();
}

std::string string_member(const jsonm::JsonValue& obj, const char* key) {
    const jsonm::JsonValue* v = obj.find(key);
    return v ? v->as_string() : std::string();
}

bool number_member(const jsonm::JsonValue& obj, const char* key, double lo, double hi, double& out, bool& bad) {
    const jsonm::JsonValue* v = obj.find(key);
    if (!v) return false;
    if (!v->is_number() || !std::isfinite(v->n) || v->n < lo || v->n > hi) {
        bad = true;
        return false;
    }
    out = v->n;
    return true;
}

bool int_member(const jsonm::JsonValue& obj, const char* key, int lo, int hi, int& out, bool& bad) {
    double n = 0.0;
    if (!number_member(obj, key, static_cast<double>(lo), static_cast<double>(hi), n, bad)) return false;
    if (std::floor(n) != n) {
        bad = true;
        return false;
    }
    out = static_cast<int>(n);
    return true;
}

uint64_t fnv1a64(std::string_view bytes) {
    uint64_t h = 14695981039346656037ull;
    for (const char c : bytes) {
        h ^= static_cast<unsigned char>(c);
        h *= 1099511628211ull;
    }
    return h;
}

std::string hex64(uint64_t value) {
    char buf[17];
    std::snprintf(buf, sizeof(buf), "%016llx", static_cast<unsigned long long>(value));
    return std::string(buf);
}

} // namespace ergo::situation::detail
