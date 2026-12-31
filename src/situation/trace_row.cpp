// The lines of a trace: writing them, and the small helpers of the format.

#include "ergo/situation/trace.h"

#include "json_text.h"
#include "json_util.h"

#include <algorithm>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

jsonm::JsonValue values_to_json(const std::map<std::string, Value>& values) {
    auto out = jsonm::JsonValue::make_object();
    for (const auto& [name, value] : values) out.set(name, detail::value_to_json(value));
    return out;
}

jsonm::JsonValue names_to_json(std::vector<std::string> names) {
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    auto out = jsonm::JsonValue::make_array();
    for (std::string& name : names) out.push(jsonm::JsonValue::make_string(std::move(name)));
    return out;
}

jsonm::JsonValue sound_to_json(const SoundState& sound) {
    auto out   = jsonm::JsonValue::make_object();
    auto buses = jsonm::JsonValue::make_object();
    for (const auto& [name, level] : sound.buses) buses.set(name, jsonm::JsonValue::make_number(level));
    out.set("events", names_to_json(sound.events));
    out.set("buses", std::move(buses));
    return out;
}

} // namespace

std::uint64_t Trace::length_of(std::size_t index) const {
    if (index >= rows.size()) return 0;
    if (index + 1 == rows.size()) return header.interval;
    return rows[index + 1].t - rows[index].t;
}

std::uint64_t Trace::end() const { return rows.empty() ? 0 : rows.back().t + header.interval; }

std::ptrdiff_t Trace::row_at(std::uint64_t t) const {
    const auto it = std::lower_bound(rows.begin(), rows.end(), t,
                                     [](const TraceRow& row, std::uint64_t value) { return row.t < value; });
    return it != rows.end() && it->t == t ? it - rows.begin() : -1;
}

std::string content_hash(std::string_view bytes) { return "fnv1a64:" + detail::hex64(detail::fnv1a64(bytes)); }

bool is_reserved_fact_name(std::string_view name) { return name.substr(0, 4) == "obs."; }

std::string to_line(const TraceHeader& header) {
    auto root = jsonm::JsonValue::make_object();
    root.set("schema", jsonm::JsonValue::make_string("ergo-situation-trace-v1"));
    root.set("unit", jsonm::JsonValue::make_string(to_string(header.unit)));
    root.set("interval", jsonm::JsonValue::make_number(static_cast<double>(header.interval)));
    if (header.unit_ms > 0.0) root.set("unit_ms", jsonm::JsonValue::make_number(header.unit_ms));
    return detail::json_line(root);
}

std::string to_line(const TraceRow& row) {
    auto root = jsonm::JsonValue::make_object();
    root.set("t", jsonm::JsonValue::make_number(static_cast<double>(row.t)));
    auto why = jsonm::JsonValue::make_array();
    if (row.why.first) why.push(jsonm::JsonValue::make_string("first"));
    if (row.why.interval) why.push(jsonm::JsonValue::make_string("interval"));
    if (row.why.facts) why.push(jsonm::JsonValue::make_string("facts"));
    root.set("why", std::move(why));
    if (row.has_shot) {
        auto shot = jsonm::JsonValue::make_object();
        shot.set("file", jsonm::JsonValue::make_string(row.shot.file));
        shot.set("hash", jsonm::JsonValue::make_string(row.shot.hash));
        root.set("shot", std::move(shot));
    }
    if (!row.facts.empty()) root.set("facts", values_to_json(row.facts));
    if (!row.gone.empty()) root.set("gone", names_to_json(row.gone));
    if (row.has_sound) root.set("sound", sound_to_json(row.sound));
    if (!row.marks.empty()) root.set("marks", values_to_json(row.marks));
    return detail::json_line(root);
}

} // namespace ergo::situation
