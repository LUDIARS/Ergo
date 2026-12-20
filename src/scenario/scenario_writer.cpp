#include "ergo/scenario/scenario_json.h"

#include <string>

#include "json_text.h"

namespace ergo::scenario {
namespace {

constexpr std::uint64_t kLargestExactInteger = 1ull << 53;  // larger seeds are written as strings

std::string seed_text(std::uint64_t seed) {
    const std::string digits = std::to_string(seed);
    return seed <= kLargestExactInteger ? digits : detail::quote(digits);
}

void append_input(const InputFrame& input, std::string& out) {
    out += "{\"tick\": " + std::to_string(input.tick);
    out += ", \"buttons\": " + std::to_string(input.buttons);
    out += ", \"axes\": [";
    for (std::size_t axis = 0; axis < kAxisCount; ++axis) {
        out += axis == 0 ? "" : ", ";
        out += detail::format_float(input.axes[axis]);
    }
    out += "]}";
}

void append_event(const GameEvent& event, std::string& out) {
    out += "{\"tick\": " + std::to_string(event.tick);
    out += ", \"module\": " + detail::quote(event.module);
    out += ", \"event\": " + detail::quote(event.event);
    out += ", \"value\": " + detail::format_number(event.value);
    out += '}';
}

/// `items` one per line at `indent`, as the body of a JSON array that starts on the current line.
template <typename Item, typename Append>
void append_lines(const std::vector<Item>& items, const std::string& indent, Append append, std::string& out) {
    if (items.empty()) {
        out += "[]";
        return;
    }
    out += "[\n";
    for (std::size_t index = 0; index < items.size(); ++index) {
        out += indent + "  ";
        append(items[index], out);
        out += index + 1 < items.size() ? ",\n" : "\n";
    }
    out += indent + "]";
}

} // namespace

std::string write_scenario(const Scenario& scenario) {
    std::string out = "{\n";
    out += "  \"schema\": " + detail::quote(kScenarioSchema) + ",\n";
    out += "  \"seed\": " + seed_text(scenario.seed) + ",\n";
    out += "  \"start_tick\": " + std::to_string(scenario.start_tick) + ",\n";
    out += "  \"end_tick\": " + std::to_string(scenario.end_tick) + ",\n";
    out += "  \"pre_roll_ticks\": " + std::to_string(scenario.pre_roll_ticks) + ",\n";
    out += "  \"initial_state\": ";
    detail::append_value(scenario.initial_state, out);
    out += ",\n  \"inputs\": ";
    append_lines(scenario.inputs, "  ", append_input, out);
    out += ",\n  \"expected\": {\n    \"events\": ";
    append_lines(scenario.expected_events, "    ", append_event, out);
    out += "\n  }\n}\n";
    return out;
}

} // namespace ergo::scenario
