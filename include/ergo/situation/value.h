#pragma once

/// ergo_situation - the value a fact or a key holds: a bool, a number (double) or a string.
/// Values of different types never compare equal and are never converted into each other.

#include <cstdint>
#include <string>
#include <utility>

namespace ergo::situation {

enum class ValueType : uint8_t { Bool, Number, String };

struct Value {
    ValueType   type = ValueType::Bool;
    bool        b    = false;
    double      n    = 0.0;
    std::string s;

    static Value boolean(bool v) {
        Value out;
        out.type = ValueType::Bool;
        out.b    = v;
        return out;
    }
    static Value number(double v) {
        Value out;
        out.type = ValueType::Number;
        out.n    = v;
        return out;
    }
    static Value text(std::string v) {
        Value out;
        out.type = ValueType::String;
        out.s    = std::move(v);
        return out;
    }

    bool is_bool() const { return type == ValueType::Bool; }
    bool is_number() const { return type == ValueType::Number; }
    bool is_string() const { return type == ValueType::String; }
};

/// Same type and same content. Numbers compare exactly.
bool operator==(const Value& a, const Value& b);
inline bool operator!=(const Value& a, const Value& b) { return !(a == b); }

/// "bool" / "number" / "string".
const char* to_string(ValueType type);
/// False for any other text.
bool value_type_from_string(const std::string& text, ValueType& out);

/// True when the library was built with ERGO_SITUATION_DEV (pin, preview, fact overrides and
/// staging work). A shipping build (ERGO_BUILD_SITUATION_LINK=OFF) returns false.
bool dev_build();

} // namespace ergo::situation
