// ergo_situation_trace - the writer and the reader of a trace: same input, same bytes (U-1); nothing
// outside the root (U-8); nothing at all in a shipping build (U-9).

#include "gtest/gtest.h"

#include "ergo/situation/trace_writer.h"
#include "observe_fixture.h"

#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace ergo::situation;
using observe::fs::path;
using observe::TempDir;

namespace {

/// Not a picture anyone can open, but it starts like a PNG, which is all the writer looks at.
std::string fake_png(const std::string& body) { return std::string("\x89PNG\r\n\x1a\n", 8) + body; }

Facts harbor(double hour) {
    Facts facts;
    facts.set("area.name", Value::text("harbor"));
    facts.set("clock.hour", Value::number(hour));
    return facts;
}

/// Ticks 0..49 with a screen at every kept moment; the hour changes at 23, "event.ferry" exists from 31 to 36.
bool play(const std::string& root, const std::string& name, std::string& err) {
    TraceOptions options;
    options.interval = 20;
    TraceWriter writer;
    if (!writer.open(root, name, options, err)) return false;
    for (std::uint64_t t = 0; t < 50; ++t) {
        Facts facts = harbor(t < 23 ? 21 : 22);
        if (t >= 31 && t < 37) facts.set("event.ferry", Value::boolean(true));
        if (!writer.due(t, facts)) continue;
        const std::string png = fake_png("screen at " + std::to_string(t));
        SoundState        sound;
        sound.events = {"gull", "amb_harbor", "gull"};
        sound.buses  = {{"ambience", 0.4}};
        TraceMoment now;
        now.t     = t;
        now.facts = &facts;
        now.png   = png;
        now.sound = &sound;
        now.marks = {{"page.index", Value::number(1)}};
        if (!writer.record(now, err)) return false;
    }
    return true;
}

std::vector<std::string> lines_of(const std::string& text) {
    std::vector<std::string> out;
    std::size_t              at = 0;
    while (at < text.size()) {
        const std::size_t end = text.find('\n', at);
        out.push_back(text.substr(at, end - at));
        at = end + 1;
    }
    return out;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

TEST(SituationTrace, SameInputGivesTheSameBytes) {
    if (!dev_build()) return;
    TempDir     dir;
    std::string err;
    ASSERT_TRUE(play(dir.root(), "a", err));
    ASSERT_TRUE(play(dir.root(), "b", err));
    const std::string a = observe::read_file(dir.path / "a" / "trace.jsonl");
    EXPECT_FALSE(a.empty());
    EXPECT_TRUE(a == observe::read_file(dir.path / "b" / "trace.jsonl"));
    EXPECT_TRUE(observe::read_file(dir.path / "a" / "shots" / "00000023.png") ==
                observe::read_file(dir.path / "b" / "shots" / "00000023.png"));
}

TEST(SituationTrace, KeepsTheFirstMomentTheIntervalAndEveryFactChange) {
    if (!dev_build()) return;
    TempDir     dir;
    std::string err;
    ASSERT_TRUE(play(dir.root(), "run", err));
    const std::vector<std::string> lines = lines_of(observe::read_file(dir.path / "run" / "trace.jsonl"));
    // 0 (first), 20 (interval), 23 (hour), 31 (ferry appears), 37 (ferry is gone), 40 (interval)
    ASSERT_EQ(lines.size(), 7u);
    EXPECT_EQ(lines[0], R"({"interval":20,"schema":"ergo-situation-trace-v1","unit":"tick","unit_ms":16.666666666666668})");
    EXPECT_TRUE(contains(lines[1], R"("facts":{"area.name":"harbor","clock.hour":21})"));
    EXPECT_TRUE(contains(lines[1], R"("t":0,"why":["first"])"));
    EXPECT_TRUE(contains(lines[2], R"("t":20,"why":["interval"])"));
    EXPECT_FALSE(contains(lines[2], R"("facts":{)"));
    EXPECT_TRUE(contains(lines[3], R"("facts":{"clock.hour":22})"));
    EXPECT_TRUE(contains(lines[3], R"("t":23,"why":["facts"])"));
    EXPECT_TRUE(contains(lines[4], R"("facts":{"event.ferry":true})"));
    EXPECT_TRUE(contains(lines[5], R"("gone":["event.ferry"])"));
    EXPECT_TRUE(contains(lines[6], R"("t":40,"why":["interval"])"));
    EXPECT_TRUE(contains(lines[6], R"("sound":{"buses":{"ambience":0.4},"events":["amb_harbor","gull"]})"));
    EXPECT_TRUE(contains(lines[6], R"("marks":{"page.index":1})"));
}

TEST(SituationTrace, OneLineHasBothReasonsWhenTheyMeet) {
    if (!dev_build()) return;
    TempDir     dir;
    std::string err;
    TraceWriter writer;
    TraceOptions options;
    options.interval = 20;
    ASSERT_TRUE(writer.open(dir.root(), "run", options, err));
    const Facts before = harbor(21), after = harbor(22);
    TraceMoment now;
    now.facts = &before;
    EXPECT_TRUE(writer.record(now, err));
    now.t = 20;
    now.facts = &after;
    EXPECT_TRUE(writer.record(now, err));
    writer.close();
    EXPECT_TRUE(contains(observe::read_file(dir.path / "run" / "trace.jsonl"), R"("why":["interval","facts"])"));
}

TEST(SituationTrace, TriggerFactsLimitWhatKeepsAMoment) {
    if (!dev_build()) return;
    TempDir      dir;
    std::string  err;
    TraceWriter  writer;
    TraceOptions options;
    options.interval      = 100;
    options.trigger_facts = {"area.name"};
    ASSERT_TRUE(writer.open(dir.root(), "run", options, err));
    Facts       facts = harbor(21);
    TraceMoment now;
    now.facts = &facts;
    EXPECT_TRUE(writer.record(now, err));
    facts.set("clock.hour", Value::number(22));
    EXPECT_FALSE(writer.due(1, facts));
    now.t = 1;
    EXPECT_TRUE(writer.record(now, err));   // not due: nothing kept, not an error
    EXPECT_EQ(writer.rows(), 1u);
    facts.set("area.name", Value::text("market"));
    EXPECT_TRUE(writer.due(2, facts));
    now.t = 2;
    EXPECT_TRUE(writer.record(now, err));
    writer.close();
    // The hour changed without a line of its own; it is written with the next kept moment.
    EXPECT_TRUE(contains(observe::read_file(dir.path / "run" / "trace.jsonl"),
                         R"("facts":{"area.name":"market","clock.hour":22})"));
}

TEST(SituationTrace, PagesAreKeptOneByOne) {
    if (!dev_build()) return;
    TempDir      dir;
    std::string  err;
    TraceWriter  writer;
    TraceOptions options;
    options.unit = Unit::Page;
    ASSERT_TRUE(writer.open(dir.root(), "run", options, err));
    const Facts facts;
    for (std::uint64_t page = 1; page <= 3; ++page) {
        EXPECT_TRUE(writer.due(page, facts));
        TraceMoment now;
        now.t     = page;
        now.facts = &facts;
        EXPECT_TRUE(writer.record(now, err));
    }
    EXPECT_EQ(writer.rows(), 3u);
    writer.close();
    EXPECT_EQ(lines_of(observe::read_file(dir.path / "run" / "trace.jsonl"))[0],
              R"({"interval":1,"schema":"ergo-situation-trace-v1","unit":"page"})");
}

TEST(SituationTrace, TakesAPictureTheHostAlreadyWrote) {
    if (!dev_build()) return;
    TempDir     dir;
    std::string err;
    TraceWriter writer;
    ASSERT_TRUE(writer.open(dir.root(), "run", {}, err));
    const std::string png = fake_png("mine");
    observe::write_file(dir.path / "run" / "captures" / "first.png", png);
    observe::write_file(dir.path / "run" / "captures" / "note.png", "not a picture");
    observe::write_file(dir.path / "outside.png", png);
    const Facts facts = harbor(21);
    TraceMoment now;
    now.facts = &facts;
    for (const char* bad : {"../outside.png", "/etc/hosts", "captures/none.png", "captures/note.png", "a\\b.png"}) {
        now.shot_file = bad;
        err.clear();
        EXPECT_FALSE(writer.record(now, err));
        EXPECT_FALSE(err.empty());
    }
    EXPECT_EQ(writer.rows(), 0u);
    now.shot_file = "captures/first.png";
    EXPECT_TRUE(writer.record(now, err));
    writer.close();
    EXPECT_TRUE(contains(observe::read_file(dir.path / "run" / "trace.jsonl"),
                         "\"shot\":{\"file\":\"captures/first.png\",\"hash\":\"" + content_hash(png) + "\"}"));
}

TEST(SituationTrace, StaysBelowItsRootAndNeverReplacesATrace) {
    if (!dev_build()) return;
    TempDir dir;
    observe::fs::create_directories(dir.path / "root");
    observe::fs::create_directories(dir.path / "elsewhere");
    const std::string root = (dir.path / "root").u8string();
    std::string       err;
    for (const char* bad : {"..", "../elsewhere", "/tmp/elsewhere", "a/../../elsewhere", "C:/x", ""}) {
        TraceWriter writer;
        err.clear();
        EXPECT_FALSE(writer.open(root, bad, {}, err));
        EXPECT_FALSE(err.empty());
    }
    std::error_code ec;
    observe::fs::create_directory_symlink(dir.path / "elsewhere", dir.path / "root" / "link", ec);
    if (!ec) {   // a system without the right to make links skips this part
        TraceWriter writer;
        EXPECT_FALSE(writer.open(root, "link", {}, err));
    }
    EXPECT_EQ(observe::entries_below(dir.path / "elsewhere"), 0u);

    ASSERT_TRUE(play(root, "run", err));
    const std::string kept = observe::read_file(dir.path / "root" / "run" / "trace.jsonl");
    TraceWriter       again;
    EXPECT_FALSE(again.open(root, "run", {}, err));
    EXPECT_TRUE(kept == observe::read_file(dir.path / "root" / "run" / "trace.jsonl"));
}

TEST(SituationTrace, RefusesWhatCannotBeKept) {
    if (!dev_build()) return;
    TempDir     dir;
    std::string err;
    TraceWriter writer;
    ASSERT_TRUE(writer.open(dir.root(), "run", {}, err));
    Facts       facts = harbor(21);
    TraceMoment now;
    now.t     = 100;
    now.facts = &facts;
    now.png   = "no picture";
    EXPECT_FALSE(writer.record(now, err));
    now.png = {};
    now.marks = {{"obs.place", Value::text("harbor")}};
    EXPECT_FALSE(writer.record(now, err));
    now.marks.clear();
    facts.set("obs.time", Value::text("night"));
    EXPECT_FALSE(writer.record(now, err));
    facts.clear("obs.time");
    facts.set("wind", Value::number(std::numeric_limits<double>::quiet_NaN()));   // no JSON form: left out
    EXPECT_TRUE(writer.record(now, err));
    now.t = 99;
    EXPECT_FALSE(writer.record(now, err));
    writer.close();
    EXPECT_FALSE(contains(observe::read_file(dir.path / "run" / "trace.jsonl"), "wind"));
    EXPECT_FALSE(writer.record(now, err));   // closed
}

TEST(SituationTrace, ShippingBuildWritesNothing) {
    if (dev_build()) return;
    TempDir     dir;
    std::string err;
    TraceWriter writer;
    EXPECT_FALSE(writer.open(dir.root(), "run", {}, err));
    EXPECT_FALSE(err.empty());
    EXPECT_FALSE(writer.is_open());
    const Facts facts = harbor(21);
    EXPECT_FALSE(writer.due(0, facts));
    const std::string png = fake_png("screen");
    TraceMoment       now;
    now.facts = &facts;
    now.png   = png;
    EXPECT_FALSE(writer.record(now, err));
    EXPECT_EQ(writer.rows(), 0u);
    EXPECT_EQ(observe::entries_below(dir.path), 0u);
}

TEST(SituationTrace, ReadsBackWhatItWrote) {
    if (!dev_build()) return;
    TempDir     dir;
    std::string err;
    ASSERT_TRUE(play(dir.root(), "run", err));
    Trace                trace;
    std::vector<Finding> findings;
    ASSERT_TRUE(load_trace(dir.root(), "run/trace.jsonl", trace, findings));
    EXPECT_TRUE(findings.empty());
    ASSERT_EQ(trace.rows.size(), 6u);
    EXPECT_EQ(trace.length_of(0), 20u);   // 0 -> 20
    EXPECT_EQ(trace.length_of(1), 3u);    // 20 -> 23
    EXPECT_EQ(trace.length_of(5), 20u);   // the last row stands for one interval
    EXPECT_EQ(trace.end(), 60u);
    EXPECT_EQ(trace.row_at(23), 2);
    EXPECT_EQ(trace.row_at(24), -1);
    std::string again = to_line(trace.header) + "\n";
    for (const TraceRow& row : trace.rows) again += to_line(row) + "\n";
    EXPECT_TRUE(again == observe::read_file(dir.path / "run" / "trace.jsonl"));
}

namespace {

const char* kHeader = R"({"schema":"ergo-situation-trace-v1","unit":"tick","interval":10})";

std::string first_code(const std::string& text) {
    Trace                trace;
    std::vector<Finding> findings;
    const bool           ok = parse_trace(text, trace, findings);
    if (findings.empty()) return ok ? "ok" : "?";
    return (ok ? "ok " : "") + findings.front().code;
}

} // namespace

TEST(SituationTrace, ReportsABrokenTrace) {
    const std::string header = std::string(kHeader) + "\n";
    const std::string row    = R"({"t":0,"why":["first"]})";
    EXPECT_EQ(first_code(header + row + "\n"), "ok");
    EXPECT_EQ(first_code(""), "TRC-C01");
    EXPECT_EQ(first_code("{\"schema\":\"something-else\"}\n"), "TRC-C01");
    EXPECT_EQ(first_code(header + "{\"t\":0,\n" + row + "\n"), "TRC-C01");
    EXPECT_EQ(first_code(header + row + "\n" + row + "\n"), "TRC-C02");
    EXPECT_EQ(first_code(header + R"({"t":0,"why":["first"],"facts":{"obs.place":"harbor"}})" + "\n"), "TRC-C02");
    EXPECT_EQ(first_code(header + R"({"t":0,"why":["first"],"facts":{"a":[1]}})" + "\n"), "TRC-C02");
    EXPECT_EQ(first_code(header + R"({"t":0,"why":["first"],"shot":{"file":"../x.png","hash":"h"}})" + "\n"), "TRC-C03");
    // The game stopped in the middle of a line: that line is lost, the rest is good.
    EXPECT_EQ(first_code(header + row + "\n{\"t\":10,\"wh"), "ok TRC-W01");
}

TEST(SituationTrace, DoesNotReadOutsideTheRoot) {
    TempDir           dir;
    const std::string text = std::string(kHeader) + "\n" + R"({"t":0,"why":["first"],"shot":{"file":"shots/a.png","hash":"h"}})" + "\n";
    observe::write_file(dir.path / "outside" / "trace.jsonl", text);
    observe::write_file(dir.path / "root" / "run" / "trace.jsonl", text);
    const std::string    root = (dir.path / "root").u8string();
    Trace                trace;
    std::vector<Finding> findings;
    EXPECT_TRUE(load_trace(root, "run/trace.jsonl", trace, findings));
    for (const std::string& bad : {std::string("../outside/trace.jsonl"), (dir.path / "outside" / "trace.jsonl").u8string()}) {
        findings.clear();
        EXPECT_FALSE(load_trace(root, bad, trace, findings));
        EXPECT_EQ(findings.size(), 1u);
        EXPECT_TRUE(trace.rows.empty() || findings.size() == 1u);
    }
    // A screens folder that is a link out of the trace dir.
    std::error_code ec;
    observe::fs::create_directory_symlink(dir.path / "outside", dir.path / "root" / "run" / "shots", ec);
    if (ec) return;
    findings.clear();
    EXPECT_FALSE(load_trace(root, "run/trace.jsonl", trace, findings));
    ASSERT_EQ(findings.size(), 1u);
    EXPECT_EQ(findings[0].code, "TRC-C03");
}
