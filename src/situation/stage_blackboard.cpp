// BlackboardStage - the variable door on an ergo::blackboard::Engine (six supported types).

#include "ergo/situation/stage_standard.h"

#include <cmath>
#include <cstdint>
#include <limits>
#include <typeindex>

namespace ergo::situation {

namespace {

using ergo::blackboard::Engine;
using ergo::blackboard::Property;

/// The stored type of `key`, or typeid(void) when it is not registered. Looking the type up
/// first keeps Engine::find<T> from logging a mismatch warning for every probe.
std::type_index stored_type(const Engine& engine, const std::string& key) {
    std::type_index found(typeid(void));
    engine.visit([&](const std::string& name, std::type_index type, const void*) {
        if (name == key) found = type;
    });
    return found;
}

template <typename T>
bool is_type(std::type_index type) {
    return type == std::type_index(typeid(T));
}

/// Write an integer property: the value must be a whole number inside T's range.
template <typename T>
bool write_integer(Engine& engine, const std::string& key, const Value& value, std::string& err) {
    if (!value.is_number() || std::floor(value.n) != value.n) {
        err = "'" + key + "' is an integer; the value is not a whole number";
        return false;
    }
    // 2^63 is not representable in int64_t, and doubles above 2^53 are not exact: stay inside.
    const double lo = static_cast<double>(std::numeric_limits<T>::min());
    const double hi = sizeof(T) >= 8 ? 9007199254740992.0 : static_cast<double>(std::numeric_limits<T>::max());
    if (value.n < (sizeof(T) >= 8 ? -hi : lo) || value.n > hi) {
        err = "'" + key + "': the value does not fit the property's integer type";
        return false;
    }
    Property<T>* property = engine.find<T>(key);
    if (!property) return false;
    property->set(static_cast<T>(value.n));
    return true;
}

template <typename T>
bool write_real(Engine& engine, const std::string& key, const Value& value, std::string& err) {
    if (!value.is_number() || !std::isfinite(value.n) ||
        std::fabs(value.n) > static_cast<double>(std::numeric_limits<T>::max())) {
        err = "'" + key + "': the value is not a number that fits the property's type";
        return false;
    }
    Property<T>* property = engine.find<T>(key);
    if (!property) return false;
    property->set(static_cast<T>(value.n));
    return true;
}

} // namespace

bool BlackboardStage::read_value(const std::string& key, Value& out) const {
    if (!engine_) return false;
    const std::type_index type = stored_type(*engine_, key);
    if (is_type<bool>(type)) {
        out = Value::boolean(engine_->find<bool>(key)->get());
    } else if (is_type<int32_t>(type)) {
        out = Value::number(static_cast<double>(engine_->find<int32_t>(key)->get()));
    } else if (is_type<int64_t>(type)) {
        out = Value::number(static_cast<double>(engine_->find<int64_t>(key)->get()));
    } else if (is_type<float>(type)) {
        out = Value::number(static_cast<double>(engine_->find<float>(key)->get()));
    } else if (is_type<double>(type)) {
        out = Value::number(engine_->find<double>(key)->get());
    } else if (is_type<std::string>(type)) {
        out = Value::text(engine_->find<std::string>(key)->get());
    } else {
        return false;
    }
    return true;
}

bool BlackboardStage::write_value(const std::string& key, const Value& value, std::string& err) {
    if (!engine_) {
        err = "no blackboard";
        return false;
    }
    const std::type_index type = stored_type(*engine_, key);
    if (is_type<bool>(type)) {
        if (!value.is_bool()) {
            err = "'" + key + "' is a bool";
            return false;
        }
        engine_->find<bool>(key)->set(value.b);
        return true;
    }
    if (is_type<std::string>(type)) {
        if (!value.is_string()) {
            err = "'" + key + "' is a string";
            return false;
        }
        engine_->find<std::string>(key)->set(value.s);
        return true;
    }
    if (is_type<int32_t>(type)) return write_integer<int32_t>(*engine_, key, value, err);
    if (is_type<int64_t>(type)) return write_integer<int64_t>(*engine_, key, value, err);
    if (is_type<float>(type)) return write_real<float>(*engine_, key, value, err);
    if (is_type<double>(type)) return write_real<double>(*engine_, key, value, err);
    err = type == std::type_index(typeid(void)) ? "'" + key + "' is not registered on the blackboard"
                                                 : "'" + key + "' has a type this door does not support";
    return false;
}

} // namespace ergo::situation
