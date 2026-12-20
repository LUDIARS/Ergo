#include "json_text.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace ergo::scenario::detail {
namespace {

constexpr int kMaxDoubleDigits = 17;  // enough for any double to round-trip
constexpr int kMaxFloatDigits  = 9;   // enough for any float to round-trip

template <typename Real>
std::string shortest(Real value, int max_digits) {
    if (!std::isfinite(value) || value == Real(0)) {
        return "0";
    }
    char text[40] = {};
    int  digits   = 1;
    for (; digits < max_digits; ++digits) {
        std::snprintf(text, sizeof(text), "%.*g", digits, static_cast<double>(value));
        if (static_cast<Real>(std::strtod(text, nullptr)) == value) {
            break;
        }
    }
    // Keep every digit before the point (10, not 1e+01) while that stays within a double's precision.
    const double magnitude = std::fabs(static_cast<double>(value));
    if (magnitude >= 1.0 && magnitude < 1e17) {
        char whole[24] = {};
        const int whole_digits = std::snprintf(whole, sizeof(whole), "%.0f", std::floor(magnitude));
        digits = std::max(digits, whole_digits);
    }
    std::snprintf(text, sizeof(text), "%.*g", digits, static_cast<double>(value));
    return text;
}

} // namespace

std::string format_number(double value) { return shortest(value, kMaxDoubleDigits); }

std::string format_float(float value) { return shortest(value, kMaxFloatDigits); }

std::string quote(const std::string& text) {
    return common::jsonm::serialize(common::jsonm::JsonValue::make_string(text));
}

namespace {

void append_array(const common::jsonm::JsonValue& value, std::string& out) {
    static const common::jsonm::JsonArray kNoItems;
    const auto& items = value.a ? *value.a : kNoItems;
    out += '[';
    for (std::size_t index = 0; index < items.size(); ++index) {
        out += index == 0 ? "" : ", ";
        append_value(items[index], out);
    }
    out += ']';
}

void append_object(const common::jsonm::JsonValue& value, std::string& out) {
    static const common::jsonm::JsonObject kNoMembers;
    const auto& members = value.o ? *value.o : kNoMembers;
    out += '{';
    const char* separator = "";
    for (const auto& [key, item] : members) {
        out += separator;
        separator = ", ";
        out += quote(key) + ": ";
        append_value(item, out);
    }
    out += '}';
}

} // namespace

void append_value(const common::jsonm::JsonValue& value, std::string& out) {
    using common::jsonm::JsonKind;
    switch (value.kind) {
        case JsonKind::Null:
            out += "null";
            break;
        case JsonKind::Bool:
            out += value.b ? "true" : "false";
            break;
        case JsonKind::Number:
            out += format_number(value.n);
            break;
        case JsonKind::String:
            out += quote(value.s);
            break;
        case JsonKind::Array:
            append_array(value, out);
            break;
        case JsonKind::Object:
            append_object(value, out);
            break;
    }
}

} // namespace ergo::scenario::detail
