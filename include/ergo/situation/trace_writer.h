#pragma once

/// TraceWriter - keeps a trace while the game runs (development builds only).
///
///     TraceWriter writer;
///     writer.open("captures", "run-01", {}, err);        // creates captures/run-01/trace.jsonl
///     ...
///     if (writer.due(tick, facts)) {                      // capture the screen only when it is kept
///         TraceMoment now;
///         now.t = tick; now.facts = &facts; now.png = capture_png(); now.sound = &sound;
///         writer.record(now, err);
///     }
///
/// The writer never captures anything itself: the host hands over a PNG (its bytes, or a file it
/// already put into the trace dir). In a build without ERGO_SITUATION_DEV open() fails and nothing
/// is ever created. Thread-compatible: used from the game's tick thread only.

#include "ergo/situation/facts.h"
#include "ergo/situation/trace.h"

#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <string_view>

namespace ergo::situation {

struct TraceOptions {
    Unit          unit     = Unit::Tick;
    std::uint64_t interval = 0;              // 0: 120 for ticks (2 s at 60 Hz), 1 for pages
    double        unit_ms  = 1000.0 / 60.0;  // not written for pages
    /// Facts whose change keeps a moment. Empty: every fact. Name the ones that matter when the
    /// game also publishes facts that move every tick (all facts are written either way).
    std::set<std::string> trigger_facts;
};

/// One moment as the host sees it. Only `t` and `facts` are required.
struct TraceMoment {
    std::uint64_t                t     = 0;
    const Facts*                 facts = nullptr;
    std::string_view             png;                 // PNG bytes; written to shots/<t>.png
    std::string                  shot_file;           // or a PNG already below the trace dir
    const SoundState*            sound = nullptr;
    std::map<std::string, Value> marks;
};

class TraceWriter {
public:
    /// Create `<root>/<name>/trace.jsonl`. `root` must exist; `name` is a relative path below it.
    /// Refuses to replace a trace that is already there.
    bool open(const std::string& root, const std::string& name, const TraceOptions& options, std::string& err);
    void close();
    bool is_open() const { return out_.is_open(); }

    /// Whether record() at `t` would keep a moment.
    bool due(std::uint64_t t, const Facts& facts) const;

    /// Keep the moment when it is due; otherwise do nothing and return true. False with a reason
    /// (and no line written) when the moment cannot be kept: `t` before the last kept one, a
    /// screen that is not a PNG or lies outside the trace dir, a reserved name, a disk error.
    bool record(const TraceMoment& now, std::string& err);

    std::uint64_t rows() const { return rows_; }

private:
    TraceWhy why(std::uint64_t t, const std::map<std::string, Value>& facts) const;
    bool     store_shot(const TraceMoment& now, TraceRow& row, std::string& err) const;

    std::ofstream                out_;
    std::string                  dir_;                // the trace dir, resolved
    TraceHeader                  header_;
    std::set<std::string>        trigger_facts_;
    std::map<std::string, Value> facts_;              // as of the last kept moment
    std::uint64_t                rows_       = 0;
    std::uint64_t                last_t_     = 0;
    std::uint64_t                next_due_   = 0;     // next point of the interval grid
};

} // namespace ergo::situation
