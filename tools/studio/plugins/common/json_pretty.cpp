#include "json_pretty.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace ergo::studio::plugins {

std::string number_text(double v) {
    if (!std::isfinite(v)) return "null";   // as JSON.stringify
    if (v == 0) return "0";                 // also -0
    // The fewest significant digits that read back to the same double, as "d.ddde+XX".
    char buf[64];
    int  count = 1;
    for (; count < 17; ++count) {
        std::snprintf(buf, sizeof(buf), "%.*e", count - 1, v);
        if (std::strtod(buf, nullptr) == v) break;
    }
    std::snprintf(buf, sizeof(buf), "%.*e", count - 1, v);
    const char* exponent = std::strchr(buf, 'e');
    const int   exp10    = exponent != nullptr ? std::atoi(exponent + 1) : 0;
    // Outside 1e-6 .. 1e21 JS writes the exponent form too ("1e+21"; small ones are rare in these files).
    if (exp10 < -6 || exp10 >= 21) {
        std::snprintf(buf, sizeof(buf), "%.*g", count, v);
        return buf;
    }
    // Inside it, plain digits: 50 is "50" and 1200 is "1200", never "5e+01" or "1.2e+03". The
    // digits are placed by hand, so a large number ends in zeros instead of the double's exact tail.
    std::string digits;
    for (const char* c = buf; c != exponent && *c != '\0'; ++c) {
        if (*c >= '0' && *c <= '9') digits.push_back(*c);
    }
    const int   last = static_cast<int>(digits.size()) - 1;   // exp10 of the last digit is exp10 - last
    std::string out  = v < 0 ? "-" : "";
    if (exp10 >= last) return out + digits + std::string(static_cast<std::size_t>(exp10 - last), '0');
    if (exp10 >= 0) return out + digits.substr(0, static_cast<std::size_t>(exp10) + 1) + "." + digits.substr(static_cast<std::size_t>(exp10) + 1);
    return out + "0." + std::string(static_cast<std::size_t>(-exp10 - 1), '0') + digits;
}

OrderedJson OrderedJson::from(const JsonValue& v) {
    OrderedJson o;
    if (v.is_array()) {
        o.kind_ = Kind::Array;
        for (const auto& e : *v.a) o.items_.push_back(from(e));
    } else if (v.is_object()) {
        o.kind_ = Kind::Object;
        for (const auto& [k, e] : *v.o) o.fields_.emplace_back(k, from(e));
    } else {
        o.scalar_ = v;
    }
    return o;
}

OrderedJson OrderedJson::object() {
    OrderedJson o;
    o.kind_ = Kind::Object;
    return o;
}

OrderedJson OrderedJson::array() {
    OrderedJson o;
    o.kind_ = Kind::Array;
    return o;
}

OrderedJson& OrderedJson::add(std::string key, OrderedJson v) {
    fields_.emplace_back(std::move(key), std::move(v));
    return *this;
}

OrderedJson& OrderedJson::push(OrderedJson v) {
    items_.push_back(std::move(v));
    return *this;
}

std::string OrderedJson::pretty() const {
    std::string out;
    write(out, 0);
    return out;
}

void OrderedJson::write(std::string& out, int indent) const {
    const std::string pad(static_cast<std::size_t>(indent + 1) * 2, ' ');
    const std::string end_pad(static_cast<std::size_t>(indent) * 2, ' ');
    switch (kind_) {
        case Kind::Scalar:
            out += scalar_.is_number() ? number_text(scalar_.n) : to_json(scalar_);
            return;
        case Kind::Array:
            if (items_.empty()) { out += "[]"; return; }
            out += "[\n";
            for (std::size_t i = 0; i < items_.size(); ++i) {
                out += pad;
                items_[i].write(out, indent + 1);
                out += i + 1 < items_.size() ? ",\n" : "\n";
            }
            out += end_pad + "]";
            return;
        case Kind::Object:
            if (fields_.empty()) { out += "{}"; return; }
            out += "{\n";
            for (std::size_t i = 0; i < fields_.size(); ++i) {
                out += pad + to_json(jstr(fields_[i].first)) + ": ";
                fields_[i].second.write(out, indent + 1);
                out += i + 1 < fields_.size() ? ",\n" : "\n";
            }
            out += end_pad + "}";
            return;
    }
}

} // namespace ergo::studio::plugins
