#include "ergo/scenario/replay.h"

#include <string>

#include "json_text.h"

namespace ergo::scenario {
namespace {

void append_event(const std::optional<GameEvent>& event, std::string& out) {
    if (!event) {
        out += "null";
        return;
    }
    out += "{\"tick\":" + std::to_string(event->tick);
    out += ",\"module\":" + detail::quote(event->module);
    out += ",\"event\":" + detail::quote(event->event);
    out += ",\"value\":" + detail::format_number(event->value);
    out += '}';
}

} // namespace

std::string replay_result_json(const ReplayResult& result) {
    std::string out = "{\"schema\":\"ergo-scenario-result-v1\"";
    out += result.ok ? ",\"ok\":true" : ",\"ok\":false";
    out += ",\"compared\":" + std::to_string(result.compared);
    if (!result.error.empty()) {
        out += ",\"error\":" + detail::quote(result.error);
    }
    out += ",\"first_diff\":";
    if (result.first_diff) {
        const EventDiff& diff = *result.first_diff;
        out += "{\"tick\":" + std::to_string(diff.tick);
        out += ",\"module\":" + detail::quote(diff.module);
        out += ",\"expected\":";
        append_event(diff.expected, out);
        out += ",\"got\":";
        append_event(diff.got, out);
        out += '}';
    } else {
        out += "null";
    }
    out += '}';
    return out;
}

} // namespace ergo::scenario
