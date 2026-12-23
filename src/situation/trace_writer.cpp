#include "ergo/situation/trace_writer.h"

#include "contained_files.h"
#include "contained_write.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <system_error>
#include <utility>

namespace ergo::situation {

namespace {

namespace fs = std::filesystem;

constexpr std::size_t kMaxShotBytes = 64 * 1024 * 1024;

bool is_png(std::string_view bytes) {
    constexpr std::string_view kSignature("\x89PNG\r\n\x1a\n", 8);
    return bytes.size() > kSignature.size() && bytes.substr(0, kSignature.size()) == kSignature;
}

bool is_writable(const Value& value) { return !value.is_number() || std::isfinite(value.n); }

/// The facts a line can hold: everything visible except numbers JSON has no form for.
std::map<std::string, Value> writable_facts(const Facts& facts) {
    std::map<std::string, Value> out;
    facts.for_each([&out](const std::string& name, const Value& value, bool) {
        if (is_writable(value)) out.emplace_hint(out.end(), name, value);
    });
    return out;
}

std::string shot_name(std::uint64_t t) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "shots/%08llu.png", static_cast<unsigned long long>(t));
    return std::string(buf);
}

} // namespace

bool TraceWriter::open(const std::string& root, const std::string& name, const TraceOptions& options,
                       std::string& err) {
    if (!dev_build()) {
        err = "this build keeps no traces (ERGO_SITUATION_DEV is not defined)";
        return false;
    }
    if (is_open()) {
        err = "a trace is already open";
        return false;
    }
    TraceHeader header;
    header.unit     = options.unit;
    header.interval = options.interval != 0 ? options.interval : (options.unit == Unit::Page ? 1 : 120);
    header.unit_ms  = options.unit == Unit::Page ? 0.0 : options.unit_ms;
    if (header.interval > kMaxTraceTime || !std::isfinite(header.unit_ms) || header.unit_ms < 0.0) {
        err = "the interval or the length of a unit is out of range";
        return false;
    }
    std::error_code ec;
    if (!fs::is_directory(fs::u8path(root), ec)) {
        err = "the root folder does not exist";
        return false;
    }
    fs::path dir, file;
    if (!detail::resolve_under(root, name, dir, err)) return false;
    if (!detail::resolve_under(root, name + "/trace.jsonl", file, err)) return false;
    if (fs::exists(fs::symlink_status(file, ec))) {
        err = "'" + name + "' already holds a trace";
        return false;
    }
    fs::create_directories(dir, ec);
    if (ec) {
        err = "'" + name + "': the folder cannot be created";
        return false;
    }
    out_.clear();
    out_.open(file, std::ios::binary | std::ios::trunc);
    out_ << to_line(header) << '\n';
    out_.flush();
    if (!out_) {
        err = "'" + name + "' cannot be written";
        close();
        return false;
    }
    dir_           = dir.u8string();
    header_        = header;
    trigger_facts_ = options.trigger_facts;
    facts_.clear();
    rows_     = 0;
    last_t_   = 0;
    next_due_ = 0;
    return true;
}

void TraceWriter::close() {
    if (out_.is_open()) out_.close();
}

TraceWhy TraceWriter::why(std::uint64_t t, const std::map<std::string, Value>& facts) const {
    TraceWhy why;
    if (rows_ == 0) {
        why.first = true;
        return why;
    }
    why.interval = t >= next_due_;
    if (trigger_facts_.empty()) {
        why.facts = facts != facts_;
        return why;
    }
    for (const std::string& name : trigger_facts_) {
        const auto now    = facts.find(name);
        const auto before = facts_.find(name);
        const bool same   = now == facts.end() ? before == facts_.end()
                                               : before != facts_.end() && now->second == before->second;
        why.facts         = why.facts || !same;
    }
    return why;
}

bool TraceWriter::due(std::uint64_t t, const Facts& facts) const {
    if (!is_open() || (rows_ > 0 && t <= last_t_)) return false;
    const TraceWhy reasons = why(t, writable_facts(facts));
    return reasons.first || reasons.interval || reasons.facts;
}

bool TraceWriter::store_shot(const TraceMoment& now, TraceRow& row, std::string& err) const {
    if (now.png.empty() && now.shot_file.empty()) return true;
    if (!now.png.empty() && !now.shot_file.empty()) {
        err = "a moment has either PNG bytes or a file, not both";
        return false;
    }
    std::string      from_file;
    std::string_view bytes = now.png;
    if (now.shot_file.empty()) {
        row.shot.file = shot_name(now.t);
    } else {
        fs::path path;
        if (!detail::resolve_under(dir_, now.shot_file, path, err)) return false;
        if (!detail::read_text_file(path, kMaxShotBytes, from_file, err)) {
            err = "'" + now.shot_file + "': " + err;
            return false;
        }
        row.shot.file = now.shot_file;
        bytes         = from_file;
    }
    if (!is_png(bytes) || bytes.size() > kMaxShotBytes) {
        err = "the screen is not a PNG (or larger than 64 MiB)";
        return false;
    }
    if (now.shot_file.empty() && !detail::write_contained_file(dir_, row.shot.file, bytes, err)) return false;
    row.shot.hash = content_hash(bytes);
    row.has_shot  = true;
    return true;
}

bool TraceWriter::record(const TraceMoment& now, std::string& err) {
    if (!is_open()) {
        err = "no trace is open";
        return false;
    }
    if (!now.facts) {
        err = "a moment needs its facts";
        return false;
    }
    if (now.t > kMaxTraceTime || (rows_ > 0 && now.t < last_t_)) {
        err = "time runs backwards (or is out of range)";
        return false;
    }
    if (rows_ > 0 && now.t == last_t_) return true;   // kept already; a later change shows in the next moment
    std::map<std::string, Value> facts = writable_facts(*now.facts);
    TraceRow                     row;
    row.why = why(now.t, facts);
    if (!row.why.first && !row.why.interval && !row.why.facts) return true;
    if (rows_ >= kMaxTraceRows || facts.size() > Facts::kMaxFacts || now.marks.size() > kMaxTraceMarks) {
        err = "the trace has reached a limit (lines, facts or marks)";
        return false;
    }
    row.t = now.t;
    for (const auto& [name, value] : facts) {
        if (is_reserved_fact_name(name)) {
            err = "fact '" + name + "': names starting with obs. are kept for observations";
            return false;
        }
        const auto before = facts_.find(name);
        if (before == facts_.end() || before->second != value) row.facts.emplace(name, value);
    }
    for (const auto& [name, value] : facts_) {
        if (facts.count(name) == 0) row.gone.push_back(name);
    }
    for (const auto& [name, value] : now.marks) {
        if (name.empty() || is_reserved_fact_name(name) || !is_writable(value)) {
            err = "mark '" + name + "' has a reserved name or a value that cannot be written";
            return false;
        }
        row.marks.emplace(name, value);
    }
    if (now.sound) {
        row.has_sound = true;
        row.sound     = *now.sound;
        for (const auto& [bus, level] : row.sound.buses) {
            if (!std::isfinite(level)) {
                err = "bus '" + bus + "' has a level that cannot be written";
                return false;
            }
        }
    }
    if (to_line(row).size() + 1024 > kMaxTraceLineBytes) {   // 1024: the shot, which is added below
        err = "the line would be larger than 1 MiB";
        return false;
    }
    if (!store_shot(now, row, err)) return false;

    out_ << to_line(row) << '\n';
    out_.flush();   // what was played so far survives a crash
    if (!out_) {
        err = "the trace cannot be written";
        return false;
    }
    if (rows_ == 0) next_due_ = now.t;
    if (now.t >= next_due_) next_due_ += ((now.t - next_due_) / header_.interval + 1) * header_.interval;
    facts_  = std::move(facts);
    last_t_ = now.t;
    ++rows_;
    return true;
}

} // namespace ergo::situation
