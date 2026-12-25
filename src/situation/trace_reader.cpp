// Reading a trace.jsonl.

#include "ergo/situation/trace.h"

#include "contained_files.h"
#include "ergo/situation/facts.h"
#include "ergo/situation/stage_recipe.h"
#include "set_parse.h"

#include <cmath>
#include <set>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;
using detail::make_finding;

/// Adds findings that name the line they are about.
struct LineReport {
    std::vector<Finding>& findings;
    std::size_t           line;

    void add(Severity severity, const char* code, std::string message) const {
        findings.push_back(make_finding(severity, code, "", "trace line " + std::to_string(line), std::move(message)));
    }
    bool fail(const char* code, std::string message) const {
        add(Severity::Error, code, std::move(message));
        return false;
    }
};

/// A whole number in [lo, 2^53].
bool time_member(const jsonm::JsonValue& obj, const char* key, double lo, std::uint64_t& out) {
    double n   = 0.0;
    bool   bad = false;
    if (!detail::number_member(obj, key, lo, static_cast<double>(kMaxTraceTime), n, bad)) return false;
    if (std::floor(n) != n) return false;
    out = static_cast<std::uint64_t>(n);
    return true;
}

bool read_header(const jsonm::JsonValue& root, TraceHeader& out, const LineReport& report) {
    const std::string schema = detail::string_member(root, "schema");
    if (schema != "ergo-situation-trace-v1") {
        return report.fail("TRC-C01", "schema is '" + schema + "', expected ergo-situation-trace-v1");
    }
    const std::string unit = detail::string_member(root, "unit");
    if (unit != "tick" && unit != "page") return report.fail("TRC-C02", "unit must be tick or page");
    out.unit = unit == "page" ? Unit::Page : Unit::Tick;
    if (!time_member(root, "interval", 1.0, out.interval)) {
        return report.fail("TRC-C02", "interval must be a whole number from 1");
    }
    bool bad = false;
    detail::number_member(root, "unit_ms", 0.0, 1.0e9, out.unit_ms, bad);
    return !bad || report.fail("TRC-C02", "unit_ms must be a number");
}

bool read_why(const jsonm::JsonValue* v, TraceWhy& out) {
    if (!v || !v->is_array() || !v->a) return false;
    for (const jsonm::JsonValue& item : *v->a) {
        const std::string reason = item.as_string();
        if (reason == "first") out.first = true;
        else if (reason == "interval") out.interval = true;
        else if (reason == "facts") out.facts = true;
        else return false;
    }
    return true;
}

bool read_values(const jsonm::JsonValue* v, std::map<std::string, Value>& out) {
    if (!v) return true;
    if (!v->is_object() || !v->o) return false;
    for (const auto& [name, item] : *v->o) {
        Value value;
        if (name.empty() || is_reserved_fact_name(name) || !detail::value_from_json(item, value)) return false;
        out.emplace(name, std::move(value));
    }
    return true;
}

bool read_names(const jsonm::JsonValue* v, std::vector<std::string>& out) {
    if (!v) return true;
    if (!v->is_array() || !v->a) return false;
    for (const jsonm::JsonValue& item : *v->a) {
        if (!item.is_string()) return false;
        out.push_back(item.s);
    }
    return true;
}

bool read_sound(const jsonm::JsonValue& v, SoundState& out) {
    if (!v.is_object() || !read_names(v.find("events"), out.events)) return false;
    const jsonm::JsonValue* buses = v.find("buses");
    if (!buses) return true;
    if (!buses->is_object() || !buses->o) return false;
    for (const auto& [name, level] : *buses->o) {
        if (!level.is_number() || !std::isfinite(level.n)) return false;
        out.buses.emplace(name, level.n);
    }
    return true;
}

bool read_row(const jsonm::JsonValue& root, TraceRow& out, const LineReport& report) {
    if (!time_member(root, "t", 0.0, out.t)) return report.fail("TRC-C02", "t must be a whole number from 0");
    if (!read_why(root.find("why"), out.why)) {
        return report.fail("TRC-C02", "why must list first / interval / facts");
    }
    if (const jsonm::JsonValue* shot = root.find("shot")) {
        out.shot.file = detail::string_member(*shot, "file");
        out.shot.hash = detail::string_member(*shot, "hash");
        if (!is_contained_relative_path(out.shot.file)) {
            return report.fail("TRC-C03", "shot '" + out.shot.file + "' is not a path inside the trace dir");
        }
        out.has_shot = true;
    }
    if (!read_values(root.find("facts"), out.facts) || !read_values(root.find("marks"), out.marks)) {
        return report.fail("TRC-C02", "facts and marks map names (not starting with obs.) to a bool, number or string");
    }
    if (!read_names(root.find("gone"), out.gone)) return report.fail("TRC-C02", "gone must list fact names");
    if (const jsonm::JsonValue* sound = root.find("sound")) {
        if (!read_sound(*sound, out.sound)) return report.fail("TRC-C02", "sound needs events and buses");
        out.has_sound = true;
    }
    return true;
}

} // namespace

bool parse_trace(std::string_view text, Trace& out, std::vector<Finding>& findings) {
    out = Trace{};
    if (text.size() > kMaxTraceBytes) {
        return LineReport{findings, 0}.fail("TRC-C01", "the trace is larger than 64 MiB");
    }
    std::set<std::string> names;
    bool                  has_header = false;
    std::size_t           line       = 0;
    std::size_t           at         = 0;
    while (at < text.size()) {
        const std::size_t      end      = text.find('\n', at);
        const bool             cut_off  = end == std::string_view::npos;
        const std::string_view body     = text.substr(at, cut_off ? std::string_view::npos : end - at);
        const LineReport       report{findings, ++line};
        at = cut_off ? text.size() : end + 1;
        jsonm::JsonValue root;
        if (!detail::parse_object(body, kMaxTraceLineBytes, root)) {
            if (cut_off && has_header) {
                report.add(Severity::Warning, "TRC-W01", "the last line was cut off and is not used");
                break;
            }
            return report.fail("TRC-C01", "not a JSON object (or larger than 1 MiB)");
        }
        if (!has_header) {
            if (!read_header(root, out.header, report)) return false;
            has_header = true;
            continue;
        }
        TraceRow row;
        if (!read_row(root, row, report)) return false;
        if (!out.rows.empty() && row.t <= out.rows.back().t) return report.fail("TRC-C02", "t does not rise");
        for (const auto& item : row.facts) names.insert(item.first);
        if (out.rows.size() >= kMaxTraceRows || names.size() > Facts::kMaxFacts || row.marks.size() > kMaxTraceMarks) {
            return report.fail("TRC-C01", "more lines, facts or marks than a trace may hold");
        }
        out.rows.push_back(std::move(row));
    }
    if (!has_header) return LineReport{findings, 1}.fail("TRC-C01", "the trace is empty");
    return true;
}

bool load_trace(const std::string& root, const std::string& file, Trace& out, std::vector<Finding>& findings) {
    const auto fail = [&findings](const char* code, const std::string& where, std::string message) {
        findings.push_back(make_finding(Severity::Error, code, "", where, std::move(message)));
        return false;
    };
    std::filesystem::path path;
    std::string           text, err;
    if (!detail::resolve_under(root, file, path, err)) return fail("TRC-C01", file, err);
    if (!detail::read_text_file(path, kMaxTraceBytes, text, err)) return fail("TRC-C01", file, err);
    if (!parse_trace(text, out, findings)) return false;
    const std::string dir = path.parent_path().u8string();
    for (const TraceRow& row : out.rows) {
        if (row.has_shot && !detail::resolve_under(dir, row.shot.file, path, err)) {
            return fail("TRC-C03", file, "t " + std::to_string(row.t) + ": " + err);
        }
    }
    return true;
}

} // namespace ergo::situation
