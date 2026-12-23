#include "ergo/situation/value.h"

namespace ergo::situation {

bool operator==(const Value& a, const Value& b) {
    if (a.type != b.type) return false;
    switch (a.type) {
        case ValueType::Bool:   return a.b == b.b;
        case ValueType::Number: return a.n == b.n;
        case ValueType::String: return a.s == b.s;
    }
    return false;
}

const char* to_string(ValueType type) {
    switch (type) {
        case ValueType::Bool:   return "bool";
        case ValueType::Number: return "number";
        case ValueType::String: return "string";
    }
    return "bool";
}

bool value_type_from_string(const std::string& text, ValueType& out) {
    if (text == "bool") {
        out = ValueType::Bool;
    } else if (text == "number") {
        out = ValueType::Number;
    } else if (text == "string") {
        out = ValueType::String;
    } else {
        return false;
    }
    return true;
}

bool dev_build() {
#ifdef ERGO_SITUATION_DEV
    return true;
#else
    return false;
#endif
}

} // namespace ergo::situation
