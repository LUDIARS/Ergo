#pragma once

/// Trace - what happened while someone played, one JSON line per moment (schema
/// ergo-situation-trace-v1): the screen, the facts that changed and what was sounding, all at the
/// same time value. Written by TraceWriter (trace_writer.h), read by the analysis (analysis.h).
///
///   <trace dir>/trace.jsonl          header line, then one line per moment
///   <trace dir>/shots/00001840.png   screens, named by the moment
///
/// The format holds no wall-clock time, so the same input always gives the same bytes.

#include "ergo/situation/definition.h"
#include "ergo/situation/finding.h"
#include "ergo/situation/value.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

constexpr std::size_t   kMaxTraceLineBytes = 1024 * 1024;
constexpr std::size_t   kMaxTraceBytes     = 64 * 1024 * 1024;
constexpr std::size_t   kMaxTraceRows      = 100000;
constexpr std::size_t   kMaxTraceMarks     = 32;
constexpr std::uint64_t kMaxTraceTime      = std::uint64_t{1} << 53;   // exact in a double

struct TraceHeader {
    Unit          unit     = Unit::Tick;
    std::uint64_t interval = 120;   // a moment is kept at least this often (in units)
    double        unit_ms  = 0.0;   // length of one unit, 0 when it has none (pages)
};

/// Why a moment was kept. More than one can hold.
struct TraceWhy {
    bool first    = false;
    bool interval = false;
    bool facts    = false;
};

struct ShotRef {
    std::string file;   // relative to the trace dir
    std::string hash;   // content_hash() of the file
};

/// What was sounding, as text: the names of the playing events and the level of each bus.
struct SoundState {
    std::vector<std::string>      events;
    std::map<std::string, double> buses;
};

struct TraceRow {
    std::uint64_t                t = 0;
    TraceWhy                     why;
    bool                         has_shot = false;
    ShotRef                      shot;
    std::map<std::string, Value> facts;      // values that changed since the row before (the first row has all)
    std::vector<std::string>     gone;       // facts that no longer exist
    bool                         has_sound = false;
    SoundState                   sound;
    std::map<std::string, Value> marks;      // host marks: values that only move forward (page number ...)
};

struct Trace {
    TraceHeader           header;
    std::vector<TraceRow> rows;              // `t` strictly rising

    /// How long row `index` stands for: up to the next row; the last row stands for one interval.
    std::uint64_t length_of(std::size_t index) const;
    /// The time the trace ends: the last row's `t` plus one interval (0 without rows).
    std::uint64_t end() const;
    /// Index of the row at exactly `t`, or -1.
    std::ptrdiff_t row_at(std::uint64_t t) const;
};

/// "fnv1a64:" and 16 hex digits. Tells whether a screen is the same one; not a protection against tampering.
std::string content_hash(std::string_view bytes);

/// Names starting with "obs." are kept for observations; neither a fact nor a mark may use one.
bool is_reserved_fact_name(std::string_view name);

/// The file's lines, without the line end.
std::string to_line(const TraceHeader& header);
std::string to_line(const TraceRow& row);

/// Parse the text of a trace.jsonl. False when an error finding was added. A broken last line (the
/// game stopped while writing) is dropped with a warning.
///
/// | code    | severity | what                                                             |
/// |---------|----------|------------------------------------------------------------------|
/// | TRC-C01 | error    | not readable, wrong schema, a broken line, a limit is exceeded   |
/// | TRC-C02 | error    | `t` does not rise, a reserved name, a member of the wrong type   |
/// | TRC-C03 | error    | a shot path that leaves the trace dir                            |
/// | TRC-W01 | warning  | the last line was cut off and is not used                        |
bool parse_trace(std::string_view text, Trace& out, std::vector<Finding>& findings);

/// Read `<root>/<file>`. Shot paths are checked against the folder of `file` (links followed), but
/// the screens themselves are not opened.
bool load_trace(const std::string& root, const std::string& file, Trace& out, std::vector<Finding>& findings);

} // namespace ergo::situation
