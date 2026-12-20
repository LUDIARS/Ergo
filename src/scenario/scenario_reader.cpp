#include "ergo/scenario/scenario_json.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>

namespace ergo::scenario {
namespace {

using common::jsonm::JsonValue;

constexpr double      kLargestExactInteger = 9007199254740992.0;  // 2^53
constexpr std::size_t kMaxScenarioBytes    = 16u * 1024u * 1024u;

/// Reads one scenario, remembering the first problem it meets.
class Reader {
public:
    explicit Reader(std::string& error) : error_(error) {}

    bool fail(const std::string& where, const std::string& what) {
        error_ = where + ": " + what;
        return false;
    }

    const JsonValue* member(const JsonValue& object, const std::string& key, const std::string& where) {
        const JsonValue* found = object.find(key);
        if (found == nullptr) {
            fail(where + key, "missing");
        }
        return found;
    }

    bool integer(const JsonValue* value, const std::string& where, double largest, std::uint64_t& out) {
        if (value == nullptr) {
            return false;
        }
        if (!value->is_number() || !(value->n >= 0.0) || value->n > largest || std::floor(value->n) != value->n) {
            return fail(where, "must be a whole number from 0 to " + std::to_string(static_cast<std::uint64_t>(largest)));
        }
        out = static_cast<std::uint64_t>(value->n);
        return true;
    }

    bool seed(const JsonValue* value, std::uint64_t& out) {
        if (value == nullptr) {
            return false;
        }
        if (!value->is_string()) {
            return integer(value, "seed", kLargestExactInteger, out);
        }
        const std::string& digits = value->s;
        const bool all_digits = !digits.empty() && digits.size() <= 20 &&
                                digits.find_first_not_of("0123456789") == std::string::npos;
        errno = 0;
        const unsigned long long parsed = all_digits ? std::strtoull(digits.c_str(), nullptr, 10) : 0;
        if (!all_digits || errno == ERANGE) {
            return fail("seed", "a string seed must be a decimal number below 2^64");
        }
        out = static_cast<std::uint64_t>(parsed);
        return true;
    }

    bool text(const JsonValue* value, const std::string& where, std::string& out) {
        if (value == nullptr) {
            return false;
        }
        if (!value->is_string() || value->s.empty()) {
            return fail(where, "must be a non-empty string");
        }
        out = value->s;
        return true;
    }

    bool number(const JsonValue* value, const std::string& where, double& out) {
        if (value == nullptr) {
            return false;
        }
        if (!value->is_number() || !std::isfinite(value->n)) {
            return fail(where, "must be a number");
        }
        out = value->n;
        return true;
    }

    const JsonValue* array(const JsonValue* value, const std::string& where) {
        if (value != nullptr && !value->is_array()) {
            fail(where, "must be an array");
            return nullptr;
        }
        return value;
    }

private:
    std::string& error_;
};

bool read_input(Reader& reader, const JsonValue& item, const std::string& where, InputFrame& frame) {
    if (!item.is_object()) {
        return reader.fail(where, "must be an object");
    }
    std::uint64_t buttons = 0;
    if (!reader.integer(reader.member(item, "tick", where), where + "tick", kLargestExactInteger, frame.tick) ||
        !reader.integer(reader.member(item, "buttons", where), where + "buttons",
                        std::numeric_limits<std::uint32_t>::max(), buttons)) {
        return false;
    }
    frame.buttons = static_cast<std::uint32_t>(buttons);
    const JsonValue* axes = reader.array(reader.member(item, "axes", where), where + "axes");
    if (axes == nullptr) {
        return false;
    }
    if (axes->a->size() != kAxisCount) {
        return reader.fail(where + "axes", "must hold " + std::to_string(kAxisCount) + " numbers");
    }
    for (std::size_t axis = 0; axis < kAxisCount; ++axis) {
        double value = 0.0;
        if (!reader.number(&(*axes->a)[axis], where + "axes[" + std::to_string(axis) + "]", value)) {
            return false;
        }
        frame.axes[axis] = static_cast<float>(value);
    }
    return true;
}

bool read_event(Reader& reader, const JsonValue& item, const std::string& where, GameEvent& event) {
    if (!item.is_object()) {
        return reader.fail(where, "must be an object");
    }
    return reader.integer(reader.member(item, "tick", where), where + "tick", kLargestExactInteger, event.tick) &&
           reader.text(reader.member(item, "module", where), where + "module", event.module) &&
           reader.text(reader.member(item, "event", where), where + "event", event.event) &&
           reader.number(reader.member(item, "value", where), where + "value", event.value);
}

bool read_inputs(Reader& reader, const JsonValue& list, Scenario& out) {
    for (std::size_t index = 0; index < list.a->size(); ++index) {
        const std::string where = "inputs[" + std::to_string(index) + "].";
        InputFrame frame;
        if (!read_input(reader, (*list.a)[index], where, frame)) {
            return false;
        }
        const std::uint64_t after = out.inputs.empty() ? out.start_tick : out.inputs.back().tick;
        if (frame.tick <= after || frame.tick > out.end_tick) {
            return reader.fail(where + "tick", "must increase and lie in (start_tick, end_tick]");
        }
        out.inputs.push_back(frame);
    }
    return true;
}

bool read_events(Reader& reader, const JsonValue& list, Scenario& out) {
    for (std::size_t index = 0; index < list.a->size(); ++index) {
        const std::string where = "expected.events[" + std::to_string(index) + "].";
        GameEvent event;
        if (!read_event(reader, (*list.a)[index], where, event)) {
            return false;
        }
        const std::uint64_t not_before = out.expected_events.empty() ? out.first_compared_tick()
                                                                     : out.expected_events.back().tick;
        if (event.tick < not_before || event.tick > out.end_tick) {
            return reader.fail(where + "tick", "must not decrease and lie in (start_tick + pre_roll_ticks, end_tick]");
        }
        out.expected_events.push_back(std::move(event));
    }
    return true;
}

bool read_header(Reader& reader, const JsonValue& root, Scenario& out) {
    const JsonValue* schema = reader.member(root, "schema", "");
    if (schema == nullptr) {
        return false;
    }
    if (schema->as_string() != kScenarioSchema) {
        return reader.fail("schema", std::string("must be \"") + kScenarioSchema + "\"");
    }
    std::uint64_t pre_roll = 0;
    if (!reader.seed(reader.member(root, "seed", ""), out.seed) ||
        !reader.integer(reader.member(root, "start_tick", ""), "start_tick", kLargestExactInteger, out.start_tick) ||
        !reader.integer(reader.member(root, "end_tick", ""), "end_tick", kLargestExactInteger, out.end_tick) ||
        !reader.integer(reader.member(root, "pre_roll_ticks", ""), "pre_roll_ticks",
                        std::numeric_limits<std::uint32_t>::max(), pre_roll)) {
        return false;
    }
    out.pre_roll_ticks = static_cast<std::uint32_t>(pre_roll);
    if (out.start_tick + out.pre_roll_ticks >= out.end_tick) {
        return reader.fail("end_tick", "must be after start_tick + pre_roll_ticks (no tick would be compared)");
    }
    const JsonValue* state = reader.member(root, "initial_state", "");
    if (state == nullptr) {
        return false;
    }
    out.initial_state = *state;
    return true;
}

} // namespace

bool read_scenario(const std::string& text, Scenario& out, std::string& error) {
    Reader reader(error);
    if (text.size() > kMaxScenarioBytes) {
        return reader.fail("scenario", "larger than " + std::to_string(kMaxScenarioBytes) + " bytes");
    }
    JsonValue root;
    common::jsonm::ParseLimits limits;
    limits.max_input_bytes = kMaxScenarioBytes;
    if (!common::jsonm::parse(text, root, limits) || !root.is_object()) {
        return reader.fail("scenario", "not a JSON object");
    }
    Scenario scenario;
    if (!read_header(reader, root, scenario)) {
        return false;
    }
    const JsonValue* inputs = reader.array(reader.member(root, "inputs", ""), "inputs");
    if (inputs == nullptr || !read_inputs(reader, *inputs, scenario)) {
        return false;
    }
    const JsonValue* expected = reader.member(root, "expected", "");
    if (expected == nullptr) {
        return false;
    }
    if (!expected->is_object()) {
        return reader.fail("expected", "must be an object");
    }
    const JsonValue* events = reader.array(reader.member(*expected, "events", "expected."), "expected.events");
    if (events == nullptr || !read_events(reader, *events, scenario)) {
        return false;
    }
    out = std::move(scenario);
    return true;
}

} // namespace ergo::scenario
