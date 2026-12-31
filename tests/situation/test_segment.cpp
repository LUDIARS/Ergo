// ergo_situation_observe - cutting a trace into segments (U-3, U-4) and taking answers about the
// boundaries (U-7). Rows are 10 units apart; the last row stands for 10 units too.

#include "gtest/gtest.h"

#include "ergo/situation/segment.h"
#include "observe_fixture.h"

#include <string>
#include <vector>

using namespace ergo::situation;
using observe::cut_by;
using observe::place_cards;
using observe::rows;
using observe::segments_text;

namespace {

const std::string H = "harbor";
const std::string M = "market";
const std::string B = "boathouse";

std::string cut_places(const std::vector<std::string>& places, std::uint64_t min_length = 0) {
    return segments_text(
        segment_trace(rows(places.size()), place_cards(places), cut_by({"obs.place"}, min_length)).layers[0]);
}

std::vector<std::string> ids(const Segmentation& result) {
    std::vector<std::string> out;
    for (const Boundary& boundary : result.boundaries) out.push_back(boundary.id);
    return out;
}

BoundaryAnswer answer(const std::string& id, std::uint64_t before, std::uint64_t after, BoundaryAnswerKind kind,
                      BoundaryDecision decision = BoundaryDecision::None) {
    return {id, observe::shot_at(before).hash, observe::shot_at(after).hash, kind, decision};
}

} // namespace

TEST(SituationSegment, CutsWhereTheObservedPlaceChanges) {
    EXPECT_EQ(cut_places({M, M, H, H, H}), "market[0,20) harbor[20,50)");
}

TEST(SituationSegment, WorksWithoutASingleHostFact) {
    const Trace        trace  = rows(4);
    const Segmentation result = segment_trace(trace, place_cards({M, M, H, H}), cut_by({"obs.place"}));
    for (const TraceRow& row : trace.rows) EXPECT_TRUE(row.facts.empty());
    ASSERT_EQ(result.layers.size(), 1u);
    EXPECT_EQ(result.layers[0].segments.size(), 2u);
    EXPECT_EQ(ids(result), std::vector<std::string>{"place@20"});
}

TEST(SituationSegment, AValueHoldsUntilTheNextCard) {
    EXPECT_EQ(cut_places({"", M, "", "", H, ""}), "market[0,40) harbor[40,60)");
}

TEST(SituationSegment, LowConfidenceDoesNotMakeABoundary) {
    std::vector<Observation> cards = place_cards({M, M, H, H, H, H});
    cards[2].confidence["place"] = 0.49;
    cards[3].confidence["place"] = 0.5;   // the limit itself is good enough
    EXPECT_EQ(segments_text(segment_trace(rows(6), cards, cut_by({"obs.place"})).layers[0]),
              "market[0,30) harbor[30,60)");
    AnalysisConfig strict = cut_by({"obs.place"});
    strict.confidence     = 0.6;
    EXPECT_EQ(segments_text(segment_trace(rows(6), cards, strict).layers[0]), "market[0,40) harbor[40,60)");
}

TEST(SituationSegment, AValueThatGoesBackAndForthSettlesOnTheMoreFrequent) {
    EXPECT_EQ(cut_places({H, H, M, H, H}), "harbor[0,50)");
    EXPECT_EQ(cut_places({M, H, M, H, M, M}), "market[0,60)");               // M H M H M: 3 to 2
    EXPECT_EQ(cut_places({H, H, H, M, H, M, M, M}), "harbor[0,60) market[60,80)");   // H M H M ties: the earlier wins
    EXPECT_EQ(cut_places({H, H, M, M, H, H}), "harbor[0,20) market[20,40) harbor[40,60)");   // two in a row is a change
    EXPECT_EQ(cut_places({M, H, H, B}), "market[0,10) harbor[10,30) boathouse[30,40)");      // no way back at the ends
}

TEST(SituationSegment, ShortSegmentsGoIntoTheirNeighbour) {
    // boathouse is 20 long, below 30: harbor (40) is longer than market (30).
    EXPECT_EQ(cut_places({M, M, M, B, B, H, H, H, H}, 30), "market[0,30) harbor[30,90)");
    // The same length as the limit stays.
    EXPECT_EQ(cut_places({M, M, M, B, B, B, H, H, H}, 30), "market[0,30) boathouse[30,60) harbor[60,90)");
    // Equal neighbours: into the one before.
    EXPECT_EQ(cut_places({M, M, M, B, B, H, H, H}, 30), "market[0,50) harbor[50,80)");
    // Between two of the same, the three become one.
    EXPECT_EQ(cut_places({H, H, H, M, M, H, H, H}, 30), "harbor[0,80)");
    // Everything is short: one segment is left.
    EXPECT_EQ(cut_places({M, H, B}, 1000), "harbor[0,30)");
}

TEST(SituationSegment, AShortSegmentPrefersTheNeighbourThatSharesMore) {
    Trace                    trace = rows(9);
    std::vector<Observation> cards = place_cards({H, H, H, H, H, H, M, M, M});
    const char*              times[] = {"day", "day", "day", "day", "night", "night", "night", "night", "night"};
    for (std::size_t i = 0; i < cards.size(); ++i) cards[i].time = times[i];
    // harbor/day 40, harbor/night 20, market/night 30: both neighbours share one value, harbor/day is longer.
    EXPECT_EQ(segments_text(segment_trace(trace, cards, cut_by({"obs.place", "obs.time"}, 30)).layers[0]),
              "harbor[0,60) market[60,90)");
    // Told apart by the place twice (place and indoor), it goes to the harbor even when that is shorter.
    for (std::size_t i = 0; i < cards.size(); ++i) {
        cards[i].has_indoor = true;
        cards[i].indoor     = i < 6;
    }
    cards[0].place = cards[1].place = B;
    const LayerSegments layer = segment_trace(trace, cards, cut_by({"obs.indoor", "obs.place", "obs.time"}, 30)).layers[0];
    EXPECT_EQ(layer.absorbed, 2u);
    ASSERT_EQ(layer.segments.size(), 2u);
    EXPECT_EQ(layer.segments[1].t0, 60u);
}

TEST(SituationSegment, WindowsAndMenusDoNotCut) {
    std::vector<Observation> cards = place_cards({H, H, H, H, H});
    cards[2].ui = {{"menu", true}, {"text_window", true}};
    EXPECT_EQ(segments_text(segment_trace(rows(5), cards, cut_by({"obs.place"})).layers[0]), "harbor[0,50)");
    AnalysisConfig       config;
    std::vector<Finding> findings;
    EXPECT_FALSE(parse_analysis_config(R"({"schema":"ergo-situation-analysis-v1","trace":"t","cards":"c",
        "vocabulary":"v","situation":"s","layers":[{"layer":"place","facts":["obs.place","obs.ui.menu"]}]})",
                                       config, findings));
    ASSERT_EQ(findings.size(), 1u);
    EXPECT_EQ(findings[0].path, "layers[0].facts");
}

TEST(SituationSegment, HostFactsStandInTheSameColumns) {
    Trace trace = rows(6);
    observe::set_text(trace, "area.name", {"quay", "quay", "quay", "", "hill", "hill"});
    AnalysisConfig config = cut_by({"area.name"});
    LayerRule      both;
    both.layer = "mixed";
    both.facts = {"obs.place", "area.name"};
    config.layers.push_back(both);
    const Segmentation result = segment_trace(trace, place_cards({M, H, H, H, H, H}), config);
    EXPECT_EQ(segments_text(result.layers[0]), "quay[0,30) -[30,40) hill[40,60)");   // a fact that is gone is a state
    EXPECT_EQ(segments_text(result.layers[1]), "market[0,10) harbor[10,30) harbor[30,40) harbor[40,60)");
}

TEST(SituationSegment, EachLayerIsCutOnItsOwn) {
    std::vector<Observation> cards = place_cards({H, H, H, H, H});
    cards[0].weather = cards[1].weather = cards[2].weather = "clear";
    cards[3].weather = cards[4].weather = "rain";
    AnalysisConfig config = cut_by({"obs.place"});
    LayerRule      weather;
    weather.layer          = "weather";
    weather.facts          = {"obs.weather"};
    weather.has_min_length = true;
    weather.min_length     = 30;   // its own limit: 20 is short here
    config.layers.push_back(weather);
    EXPECT_EQ(segments_text(segment_trace(rows(5), cards, config).layers[1]), "clear[0,50)");
    config.layers[1].min_length = 20;
    const Segmentation result = segment_trace(rows(5), cards, config);
    EXPECT_EQ(segments_text(result.layers[0]), "harbor[0,50)");
    EXPECT_EQ(segments_text(result.layers[1]), "clear[0,30) rain[30,50)");
}

TEST(SituationSegment, ABoundaryHasTheScreensOnEitherSide) {
    Trace trace = rows(6);
    trace.rows[2].has_shot = false;   // the last row of the market has no screen
    const Segmentation result = segment_trace(trace, place_cards({M, M, "", H, H, H}), cut_by({"obs.place"}));
    ASSERT_EQ(result.boundaries.size(), 1u);
    const Boundary& boundary = result.boundaries[0];
    EXPECT_EQ(boundary.id, "place@30");
    EXPECT_TRUE(boundary.has_pair);
    EXPECT_EQ(boundary.before.t, 10u);
    EXPECT_EQ(boundary.after.t, 30u);
    EXPECT_EQ(boundary.after.shot.hash, observe::shot_at(30).hash);
    ASSERT_EQ(boundary.changed.size(), 1u);
    EXPECT_EQ(boundary.changed[0].fact, "obs.place");
    EXPECT_EQ(result.to_confirm(), 1u);
}

TEST(SituationSegment, WithoutAScreenThereIsNothingToConfirm) {
    Trace trace = rows(4);
    for (TraceRow& row : trace.rows) row.has_shot = false;
    observe::set_text(trace, "area.name", {"quay", "quay", "hill", "hill"});
    const Segmentation result = segment_trace(trace, {}, cut_by({"area.name"}));
    ASSERT_EQ(result.boundaries.size(), 1u);
    EXPECT_FALSE(result.boundaries[0].has_pair);
    EXPECT_EQ(result.to_confirm(), 0u);
}

TEST(SituationAnswers, SameMarksTheBoundaryAndLeavesTheSegments) {
    const std::vector<std::string> places = {M, M, H, H, B, B};
    const std::vector<BoundaryAnswer> answers = {answer("place@20", 10, 20, BoundaryAnswerKind::Same)};
    const Segmentation before = segment_trace(rows(6), place_cards(places), cut_by({"obs.place"}));
    const Segmentation after  = segment_trace(rows(6), place_cards(places), cut_by({"obs.place"}), answers);
    EXPECT_EQ(before.to_confirm(), 2u);
    EXPECT_EQ(after.to_confirm(), 1u);
    ASSERT_EQ(after.boundaries.size(), 2u);
    EXPECT_TRUE(after.boundaries[0].answer == BoundaryAnswerKind::Same);
    EXPECT_FALSE(after.boundaries[0].removed);
    EXPECT_EQ(segments_text(after.layers[0]), segments_text(before.layers[0]));
    EXPECT_TRUE(after.findings.empty());
}

TEST(SituationAnswers, OnlyAPersonsDecisionRemovesABoundary) {
    const std::vector<std::string> places = {M, M, M, H, H, B, B};
    const Segmentation result =
        segment_trace(rows(7), place_cards(places), cut_by({"obs.place"}),
                      {answer("place@30", 20, 30, BoundaryAnswerKind::Same, BoundaryDecision::Remove)});
    EXPECT_EQ(segments_text(result.layers[0]), "market[0,50) boathouse[50,70)");   // market was longer
    ASSERT_EQ(result.boundaries.size(), 2u);
    EXPECT_TRUE(result.boundaries[0].removed);
    EXPECT_FALSE(result.boundaries[1].removed);
    EXPECT_EQ(result.to_confirm(), 1u);
}

TEST(SituationAnswers, RemovingOneSideOfAVisitJoinsAllThree) {
    const Segmentation result =
        segment_trace(rows(8), place_cards({H, H, H, M, M, H, H, H}), cut_by({"obs.place"}),
                      {answer("place@30", 20, 30, BoundaryAnswerKind::None, BoundaryDecision::Remove)});
    EXPECT_EQ(segments_text(result.layers[0]), "harbor[0,80)");
    EXPECT_TRUE(result.boundaries[0].removed);
    EXPECT_TRUE(result.boundaries[1].removed);
    EXPECT_EQ(result.to_confirm(), 0u);
}

TEST(SituationAnswers, AnswersAboutOtherScreensAreNotUsed) {
    const Segmentation result =
        segment_trace(rows(4), place_cards({M, M, H, H}), cut_by({"obs.place"}),
                      {answer("place@20", 0, 20, BoundaryAnswerKind::Same), answer("place@30", 20, 30, BoundaryAnswerKind::Same),
                       answer("place@20", 10, 20, BoundaryAnswerKind::Changed),
                       answer("place@20", 10, 20, BoundaryAnswerKind::Same)});
    ASSERT_EQ(result.findings.size(), 3u);
    EXPECT_EQ(result.findings[0].code, "ANS-C02");
    EXPECT_EQ(result.findings[1].code, "ANS-C01");
    EXPECT_EQ(result.findings[2].code, "ANS-C04");
    EXPECT_TRUE(result.boundaries[0].answer == BoundaryAnswerKind::Changed);
}

TEST(SituationAnswers, ReadsTheAnswersFile) {
    std::vector<BoundaryAnswer> answers;
    std::vector<Finding>        findings;
    ASSERT_TRUE(parse_boundary_answers(R"({"schema":"ergo-situation-boundary-answers-v1","answers":[
        {"id":"place@20","pair":["a","b"],"answer":"same","note":"looks alike"},
        {"id":"place@30","pair":["b","c"],"answer":"unsure","decision":"keep"},
        {"id":"place@40","pair":["b"],"answer":"same"},
        {"id":"place@50","pair":["b","c"],"answer":"maybe"},
        {"id":"place@60","pair":["b","c"]}]})", answers, findings));
    ASSERT_EQ(answers.size(), 2u);
    EXPECT_TRUE(answers[0].answer == BoundaryAnswerKind::Same);
    EXPECT_EQ(answers[0].after_hash, "b");
    EXPECT_TRUE(answers[1].decision == BoundaryDecision::Keep);
    EXPECT_EQ(findings.size(), 3u);
    EXPECT_FALSE(parse_boundary_answers("{}", answers, findings));
}
