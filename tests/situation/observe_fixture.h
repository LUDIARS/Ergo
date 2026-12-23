#pragma once

// Traces and cards built in code for the tests of ergo_situation_observe, still at the fictional
// harbor. Rows are 10 units apart, every row has a screen.

#include "ergo/situation/analysis_config.h"
#include "ergo/situation/observation.h"
#include "ergo/situation/segment.h"
#include "ergo/situation/trace.h"
#include "ergo/situation/vocabulary.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace observe {

namespace fs = std::filesystem;
using namespace ergo::situation;

inline Vocabulary words() {
    Vocabulary out;
    out.add("indoor", {"setting"}, "");
    out.add("outdoor", {"setting"}, "");
    for (const char* tag : {"harbor", "market", "boathouse"}) out.add(tag, {"place"}, "");
    for (const char* tag : {"day", "evening", "night"}) out.add(tag, {"time"}, "");
    for (const char* tag : {"none", "clear", "fog"}) out.add(tag, {"weather"}, "");
    out.add("rain", {"weather", "sound_source"}, "");
    out.add("walk", {"activity"}, "");
    out.add("dim", {"light_level"}, "");
    out.add("bright", {"light_level"}, "");
    out.add("cool", {"light_tone"}, "");
    out.add("street_lamp", {"light_source"}, "");
    out.add("moon", {"light_source"}, "");
    out.add("person", {"subject"}, "");
    out.add("crane", {"subject"}, "");
    for (const char* tag : {"quiet", "lonely", "lively", "uneasy"}) out.add(tag, {"mood"}, "");
    for (const char* tag : {"waves", "gull", "distant_engine"}) out.add(tag, {"sound_source"}, "");
    return out;
}

constexpr std::uint64_t kStep = 10;

inline ShotRef shot_at(std::uint64_t t) {
    return {"shots/" + std::to_string(t) + ".png", "fnv1a64:hash-" + std::to_string(t)};
}

/// `count` rows at 0, 10, 20 ...
inline Trace rows(std::size_t count) {
    Trace trace;
    trace.header.interval = kStep;
    for (std::size_t i = 0; i < count; ++i) {
        TraceRow row;
        row.t            = i * kStep;
        row.why.first    = i == 0;
        row.why.interval = i != 0;
        row.has_shot     = true;
        row.shot         = shot_at(row.t);
        trace.rows.push_back(std::move(row));
    }
    return trace;
}

/// Give a fact the listed values, one per row, as changes ("" = the fact does not exist).
inline void set_text(Trace& trace, const std::string& fact, const std::vector<std::string>& values) {
    std::string last;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (values[i] == last) continue;
        if (values[i].empty()) trace.rows[i].gone.push_back(fact);
        else trace.rows[i].facts[fact] = Value::text(values[i]);
        last = values[i];
    }
}

inline void set_number(Trace& trace, const std::string& fact, const std::vector<double>& values) {
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i == 0 || values[i] != values[i - 1]) trace.rows[i].facts[fact] = Value::number(values[i]);
    }
}

inline void set_mark(Trace& trace, const std::string& mark, const std::vector<double>& values) {
    for (std::size_t i = 0; i < values.size(); ++i) trace.rows[i].marks[mark] = Value::number(values[i]);
}

/// One card per listed place, one per row; "" leaves the row without a card.
inline std::vector<Observation> place_cards(const std::vector<std::string>& places) {
    std::vector<Observation> out;
    for (std::size_t i = 0; i < places.size(); ++i) {
        if (places[i].empty()) continue;
        Observation card;
        card.t         = i * kStep;
        card.shot      = shot_at(card.t).file;
        card.shot_hash = shot_at(card.t).hash;
        card.place     = places[i];
        out.push_back(std::move(card));
    }
    return out;
}

/// Cut one layer "place" by the given facts; segments may be as short as one row.
inline AnalysisConfig cut_by(const std::vector<std::string>& facts, std::uint64_t min_length = 0) {
    AnalysisConfig config;
    config.has_min_length = true;
    config.min_length     = min_length;
    LayerRule rule;
    rule.layer = "place";
    rule.facts = facts;
    config.layers.push_back(rule);
    return config;
}

/// "harbor[0,30) market[30,60)": the first value of every segment of the layer, with its times.
inline std::string segments_text(const LayerSegments& layer) {
    std::string out;
    for (const Segment& segment : layer.segments) {
        if (!out.empty()) out += ' ';
        const FactState& value = segment.values.front();
        if (!value) out += '-';
        else if (value->is_string()) out += value->s;
        else if (value->is_number()) out += std::to_string(static_cast<int>(value->n));
        else out += value->b ? "true" : "false";
        out += "[" + std::to_string(segment.t0) + "," + std::to_string(segment.t1) + ")";
    }
    return out;
}

inline std::string read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

inline void write_file(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

/// A folder of its own for one test, removed at the end.
struct TempDir {
    fs::path path;

    TempDir() {
        static int serial = 0;
        const auto stamp  = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("ergo_situation_" + std::to_string(stamp) + "_" + std::to_string(++serial));
        fs::create_directories(path);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    TempDir(const TempDir&)            = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::string root() const { return path.u8string(); }
};

/// How many files and folders are below `dir`.
inline std::size_t entries_below(const fs::path& dir) {
    std::size_t     n = 0;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) ++n;
    return n;
}

} // namespace observe
