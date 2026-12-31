// ergo_situation_observe - a whole run from files to files: the same bytes every time (U-3, U-7) and
// nothing read or written outside the root (U-8).

#include "gtest/gtest.h"

#include "ergo/situation/analysis.h"
#include "harbor_fixture.h"
#include "observe_fixture.h"

#include <string>
#include <vector>

using namespace ergo::situation;
using observe::read_file;
using observe::TempDir;
using observe::write_file;

namespace {

const char* kConfig = R"({"schema":"ergo-situation-analysis-v1","trace":"run/trace.jsonl",
  "cards":"run/cards.jsonl","vocabulary":"words.json","situation":"situation","min_length":0,
  "layers":[{"layer":"place","facts":["obs.place"]}]})";

std::string card_line(std::uint64_t t, const std::string& place) {
    const ShotRef shot = observe::shot_at(t);
    return R"({"schema":"ergo-situation-observation-v1","t":)" + std::to_string(t) + R"(,"shot":")" + shot.file +
           R"(","shot_hash":")" + shot.hash + R"(","observer":{"kind":"hand","model":"none","prompt":"obs-1"},)" +
           R"("place":{"value":")" + place + "\"}}\n";
}

/// A project folder: a trace of four rows (market, market, harbor, harbor), its cards, a vocabulary and a set.
struct Project {
    TempDir     dir;
    std::string root;

    Project() : root((dir.path / "project").u8string()) {
        Trace trace = observe::rows(4);
        observe::set_text(trace, "area.name", {"town", "town", "harbor", "harbor"});
        std::string text = to_line(trace.header) + "\n";
        for (const TraceRow& row : trace.rows) text += to_line(row) + "\n";
        put("run/trace.jsonl", text);
        put("run/cards.jsonl", card_line(0, "market") + card_line(10, "market") + card_line(20, "harbor") + card_line(30, "harbor"));
        put("words.json", R"({"schema":"clio-vocabulary-v1","tags":[{"tag":"harbor","groups":["place"]},{"tag":"market","groups":["place"]}]})");
        put("analysis.json", kConfig);
        put("situation/set.json", harbor::set_json());
        put("situation/keys.json", harbor::keys_json());
        put("situation/facts.json", harbor::facts_json());
        put("situation/situations/harbor-day.situation.json", harbor::day_json());
    }

    void put(const std::string& path, const std::string& text) const {
        write_file(observe::fs::u8path(root) / observe::fs::u8path(path), text);
    }

    /// The whole result as one text, or the codes of what went wrong.
    std::string run(const AnalysisOverrides& overrides = {}, const std::string& config = "analysis.json") const {
        AnalysisInput        input;
        std::vector<Finding> findings;
        if (!load_analysis(root, config, overrides, input, findings)) {
            std::string codes = "failed";
            for (const Finding& finding : findings) codes += " " + finding.code;
            return codes;
        }
        std::string out;
        for (const AnalysisFile& file : analyze(input).files) out += "== " + file.path + "\n" + file.text;
        return out;
    }
};

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

TEST(SituationAnalysis, TheSameFilesGiveTheSameBytes) {
    const Project     project;
    const std::string first = project.run();
    EXPECT_TRUE(contains(first, "== situations/harbor.situation.json"));
    EXPECT_TRUE(contains(first, "== analysis/segments.json"));
    EXPECT_TRUE(first == project.run());
    // The order of the lines in the cards file does not matter.
    project.put("run/cards.jsonl", card_line(30, "harbor") + card_line(0, "market") + card_line(20, "harbor") + card_line(10, "market"));
    EXPECT_TRUE(first == project.run());
}

TEST(SituationAnalysis, AnswersAreTakenInTheSameWayEveryTime) {
    const Project     project;
    const std::string before = project.run();
    EXPECT_TRUE(contains(before, "\"state\": \"to_confirm\""));
    EXPECT_FALSE(contains(before, "\"mark\": \"same\""));
    project.put("run/answers.json",
                R"({"schema":"ergo-situation-boundary-answers-v1","answers":[{"id":"place@20","pair":["fnv1a64:hash-10","fnv1a64:hash-20"],"answer":"same"}]})");
    AnalysisOverrides overrides;
    overrides.answers       = "run/answers.json";
    const std::string after = project.run(overrides);
    EXPECT_TRUE(contains(after, "\"mark\": \"same\""));
    EXPECT_TRUE(contains(after, "\"to_confirm\": 0"));
    EXPECT_TRUE(after == project.run(overrides));
    // Only the list of boundaries differs: the mark does not move a segment.
    const std::string segments = "== analysis/segments.json";
    EXPECT_TRUE(before.substr(before.find(segments)) == after.substr(after.find(segments)));
}

TEST(SituationAnalysis, CountsWhatAPersonHasToLookAt) {
    const Project project;
    project.put("run/cards.jsonl", card_line(0, "market") + card_line(10, "market") + card_line(20, "harbor") + card_line(30, "moonbase"));
    AnalysisInput        input;
    std::vector<Finding> findings;
    ASSERT_TRUE(load_analysis(project.root, "analysis.json", {}, input, findings));
    const AnalysisCounts counts = analyze(input).counts;
    EXPECT_EQ(counts.cards_accepted, 3u);
    EXPECT_EQ(counts.cards_rejected, 1u);
    EXPECT_EQ(counts.boundaries, 1u);
    EXPECT_EQ(counts.to_confirm, 1u);
    EXPECT_EQ(counts.situations, 2u);
}

TEST(SituationAnalysis, ReadsNothingOutsideTheRoot) {
    const Project project;
    // Good files, only in the wrong place: reading them would succeed.
    for (const char* name : {"trace.jsonl", "cards.jsonl"}) {
        write_file(project.dir.path / "outside" / name,
                   read_file(observe::fs::u8path(project.root) / "run" / name));
    }
    write_file(project.dir.path / "outside" / "analysis.json", kConfig);
    const std::string absolute = (project.dir.path / "outside" / "cards.jsonl").u8string();
    AnalysisOverrides overrides;
    overrides.trace = "../outside/trace.jsonl";
    EXPECT_EQ(project.run(overrides), "failed PTH-C01");
    overrides       = {};
    overrides.cards = "../outside/cards.jsonl";
    EXPECT_EQ(project.run(overrides), "failed PTH-C01");
    overrides.cards = absolute;
    EXPECT_EQ(project.run(overrides), "failed PTH-C01");
    overrides         = {};
    overrides.answers = "run/../../outside/cards.jsonl";
    EXPECT_EQ(project.run(overrides), "failed PTH-C01");
    EXPECT_EQ(project.run({}, "../outside/analysis.json"), "failed PTH-C01");
    for (const char* member : {"vocabulary", "situation", "trace", "cards", "answers", "out", "expected"}) {
        std::string config = kConfig;
        config.insert(1, "\"" + std::string(member) + "\":\"../outside/x\",");
        // The last member of a name wins, so take the original one out.
        const std::string original = "\"" + std::string(member) + "\":\"";
        const std::size_t second   = config.find(original, original.size() + 2);
        if (second != std::string::npos) config.erase(second, config.find(',', second) + 1 - second);
        project.put("bad.json", config);
        EXPECT_EQ(project.run({}, "bad.json"), "failed CFG-C01");
    }
    std::error_code ec;
    observe::fs::create_symlink(project.dir.path / "outside" / "cards.jsonl",
                                observe::fs::u8path(project.root) / "run" / "linked.jsonl", ec);
    if (ec) return;   // no right to make links here
    overrides       = {};
    overrides.cards = "run/linked.jsonl";
    EXPECT_EQ(project.run(overrides), "failed PTH-C01");
}

TEST(SituationAnalysis, WritesNothingOutsideTheRoot) {
    const Project project;
    observe::fs::create_directories(project.dir.path / "outside");
    const std::vector<AnalysisFile> files = {{"analysis/a.json", "{}\n"}};
    std::vector<std::string>        leftovers;
    std::string                     err;
    for (const std::string& bad : {std::string("../outside"), (project.dir.path / "outside").u8string(), std::string("a/../../outside"), std::string()}) {
        err.clear();
        EXPECT_FALSE(write_analysis(project.root, bad, files, leftovers, err));
        EXPECT_FALSE(err.empty());
    }
    EXPECT_FALSE(write_analysis(project.root, "out", {{"../../outside/a.json", "{}"}}, leftovers, err));
    std::error_code ec;
    observe::fs::create_directory_symlink(project.dir.path / "outside", observe::fs::u8path(project.root) / "linked", ec);
    if (!ec) EXPECT_FALSE(write_analysis(project.root, "linked", files, leftovers, err));
    EXPECT_EQ(observe::entries_below(project.dir.path / "outside"), 0u);
}

TEST(SituationAnalysis, DoesNotWriteIntoASetInUse) {
    const Project            project;
    std::vector<std::string> leftovers;
    std::string              err;
    const auto               day = observe::fs::u8path(project.root) / "situation" / "situations" / "harbor-day.situation.json";
    const std::string        kept = read_file(day);
    EXPECT_FALSE(write_analysis(project.root, "situation", {{"situations/harbor-day.situation.json", "{}\n"}}, leftovers, err));
    EXPECT_TRUE(kept == read_file(day));
}

TEST(SituationAnalysis, WritesComparesAndNamesWhatIsLeft) {
    const Project            project;
    std::vector<std::string> leftovers, differences;
    std::string              err;
    const std::vector<AnalysisFile> files = {{"analysis/a.json", "{\n}\n"}, {"work/b.json", "{}\n"}};
    ASSERT_TRUE(write_analysis(project.root, "out", files, leftovers, err));
    EXPECT_TRUE(leftovers.empty());
    ASSERT_TRUE(compare_analysis(project.root, "out", files, differences, err));
    EXPECT_TRUE(differences.empty());
    project.put("out/analysis/a.json", "{\r\n}\r\n");   // checked out with CRLF: still the same
    ASSERT_TRUE(compare_analysis(project.root, "out", files, differences, err));
    EXPECT_TRUE(differences.empty());
    project.put("out/work/b.json", "{\"x\":1}\n");
    project.put("out/work/old.json", "{}\n");
    ASSERT_TRUE(compare_analysis(project.root, "out", {files[0], files[1], {"new.json", ""}}, differences, err));
    EXPECT_EQ(differences.size(), 3u);   // different, not produced, not expected
    ASSERT_TRUE(write_analysis(project.root, "out", files, leftovers, err));
    EXPECT_EQ(leftovers, std::vector<std::string>{"work/old.json"});
    EXPECT_FALSE(compare_analysis(project.root, "nowhere", files, differences, err));
}

TEST(SituationAnalysis, SaysWhenTheSetHasNoSuchLayer) {
    const Project project;
    std::string   config = kConfig;
    config.replace(config.find("\"layer\":\"place\""), 15, "\"layer\":\"mood\"");
    project.put("analysis.json", config);
    AnalysisInput        input;
    std::vector<Finding> findings;
    ASSERT_TRUE(load_analysis(project.root, "analysis.json", {}, input, findings));
    EXPECT_TRUE(has_errors(analyze(input).findings));
}
