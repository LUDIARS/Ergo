// ergo_situation_observe - proposals for `when` and how well they fit (U-5). The expected numbers are
// worked out by hand from the tables in the comments: every row stands for 10 units.

#include "gtest/gtest.h"

#include "ergo/situation/condition_candidates.h"
#include "ergo/situation/drafts.h"
#include "observe_fixture.h"

#include <string>
#include <vector>

using namespace ergo::situation;
using observe::cut_by;
using observe::place_cards;
using observe::rows;

namespace {

/// The proposals for the segments of `place` on a layer cut by obs.place.
ConditionChoice propose(const Trace& trace, const std::vector<std::string>& places, const std::string& place,
                        AnalysisConfig config = cut_by({"obs.place"})) {
    const Segmentation       result = segment_trace(trace, place_cards(places), config);
    std::vector<std::size_t> wanted;
    for (std::size_t i = 0; i < result.layers[0].segments.size(); ++i) {
        const FactState& value = result.layers[0].segments[i].values[0];
        if (value && value->s == place) wanted.push_back(i);
    }
    return propose_condition(trace, result.layers[0], wanted, config.layers[0], config);
}

std::string method(const ConditionChoice& choice) {
    return choice.choice() ? to_string(choice.choice()->method) : "none";
}

} // namespace

TEST(SituationCondition, FitsAreTheHandWorkedOnes) {
    // row        0       1       2       3       4       5       6       7       8       9
    // seen       market  market  harbor  harbor  harbor  harbor  harbor  boathouse (3 rows)
    // area.name  town    town    town    quay    quay    quay    quay    quay    shed    shed
    Trace trace = rows(10);
    observe::set_text(trace, "area.name", {"town", "town", "town", "quay", "quay", "quay", "quay", "quay", "shed", "shed"});
    const std::vector<std::string> places = {"market", "market", "harbor", "harbor", "harbor",
                                             "harbor", "harbor", "boathouse", "boathouse", "boathouse"};
    AnalysisConfig config = cut_by({"obs.place"});
    config.accept_inside  = 0.8;
    config.accept_outside = 0.2;
    const ConditionChoice choice = propose(trace, places, "harbor", config);
    ASSERT_EQ(choice.candidates.size(), 1u);
    // quay covers rows 3..6 of the harbor's rows 2..6: 40 of 50. Outside it is also row 7: 10 of 50.
    const ConditionCandidate& fact = choice.candidates[0];
    EXPECT_EQ(to_json(fact.when), R"({"all":[{"fact":"area.name","op":"eq","value":"quay"}]})");
    EXPECT_EQ(fact.fit.inside_hit, 40u);
    EXPECT_EQ(fact.fit.inside_total, 50u);
    EXPECT_EQ(fact.fit.outside_hit, 10u);
    EXPECT_EQ(fact.fit.outside_total, 50u);
    EXPECT_DOUBLE_EQ(fact.fit.inside(), 0.8);
    EXPECT_DOUBLE_EQ(fact.fit.outside(), 0.2);
    EXPECT_TRUE(fact.accepted);
    EXPECT_FALSE(fact.provisional);
    EXPECT_EQ(method(choice), "facts");
}

TEST(SituationCondition, RowsCountByTheTimeTheyStandFor) {
    // The hour changes between two regular rows: the row at 15 stands for 5 units, the one at 10 too.
    Trace trace = rows(4);
    TraceRow extra;
    extra.t = 15;
    trace.rows.insert(trace.rows.begin() + 2, extra);
    trace.rows[0].facts["clock.hour"] = Value::number(18);
    trace.rows[2].facts["clock.hour"] = Value::number(22);
    // seen: harbor from 10 on. hour 22 from 15 on.
    std::vector<Observation> cards = place_cards({"market", "harbor", "harbor", "harbor"});
    AnalysisConfig           config = cut_by({"obs.place"});
    config.accept_inside            = 0.8;
    const Segmentation    result = segment_trace(trace, cards, config);
    const ConditionChoice choice = propose_condition(trace, result.layers[0], {1}, config.layers[0], config);
    ASSERT_FALSE(choice.candidates.empty());
    // Inside 10..40 the hour is 18 for 5 units and 22 for 25; outside it is 18 for 10. The 5 units are
    // the fact lagging behind; 25 of 30 is above the 0.8 asked for, so 18 is left out.
    EXPECT_EQ(to_json(choice.candidates[0].when), R"({"all":[{"fact":"clock.hour","op":"eq","value":22}]})");
    EXPECT_EQ(choice.candidates[0].fit.inside_hit, 25u);
    EXPECT_EQ(choice.candidates[0].fit.inside_total, 30u);
    EXPECT_EQ(choice.candidates[0].fit.outside_hit, 0u);
    EXPECT_EQ(choice.candidates[0].fit.outside_total, 10u);
}

TEST(SituationCondition, AllHelpfulFactsAndThenTheFewestThatDoAsWell) {
    // seen       market market harbor harbor harbor boathouse
    // area.name  town   quay   quay   quay   quay   shed
    // clock.hour 16     16     22     22     22     22
    // weather    clear  clear  clear  clear  clear  clear     (the same everywhere: no help)
    Trace trace = rows(6);
    observe::set_text(trace, "area.name", {"town", "quay", "quay", "quay", "quay", "shed"});
    observe::set_number(trace, "clock.hour", {16, 16, 22, 22, 22, 22});
    observe::set_text(trace, "weather.kind", {"clear", "clear", "clear", "clear", "clear", "clear"});
    const std::vector<std::string> places = {"market", "market", "harbor", "harbor", "harbor", "boathouse"};
    const ConditionChoice harbor = propose(trace, places, "harbor");
    ASSERT_EQ(harbor.candidates.size(), 1u);   // both are needed, so there is no shorter form
    EXPECT_EQ(to_json(harbor.candidates[0].when),
              R"({"all":[{"fact":"area.name","op":"eq","value":"quay"},{"fact":"clock.hour","op":"eq","value":22}]})");
    EXPECT_EQ(harbor.candidates[0].fit.outside_hit, 0u);

    const ConditionChoice boathouse = propose(trace, places, "boathouse");
    ASSERT_EQ(boathouse.candidates.size(), 2u);
    EXPECT_TRUE(boathouse.candidates[1].method == ConditionMethod::FactsMin);
    EXPECT_EQ(to_json(boathouse.candidates[1].when), R"({"all":[{"fact":"area.name","op":"eq","value":"shed"}]})");
    EXPECT_EQ(method(boathouse), "facts");   // the shorter one is a proposal, not the choice
}

TEST(SituationCondition, AnHourThatPassesMidnightIsWrittenAsTwoEnds) {
    // seen       harbor x3 (22, 23, 1)  market x3 (8, 12, 18)
    Trace trace = rows(6);
    observe::set_number(trace, "clock.hour", {22, 23, 1, 8, 12, 18});
    const std::vector<std::string> places = {"harbor", "harbor", "harbor", "market", "market", "market"};
    const ConditionChoice night = propose(trace, places, "harbor");
    ASSERT_FALSE(night.candidates.empty());
    EXPECT_EQ(to_json(night.candidates[0].when),
              R"({"all":[{"any":[{"fact":"clock.hour","op":"le","value":1},{"fact":"clock.hour","op":"ge","value":22}]}]})");
    EXPECT_EQ(night.candidates[0].fit.inside_hit, 30u);
    EXPECT_EQ(night.candidates[0].fit.outside_hit, 0u);
    const ConditionChoice day = propose(trace, places, "market");
    EXPECT_EQ(to_json(day.candidates[0].when),
              R"({"all":[{"fact":"clock.hour","op":"ge","value":8},{"fact":"clock.hour","op":"le","value":18}]})");
}

TEST(SituationCondition, AMissingFactIsNotAHit) {
    // event.ferry exists on rows 2..3 only; seen harbor on rows 2..4.
    Trace trace = rows(6);
    trace.rows[2].facts["event.ferry"] = Value::boolean(true);
    trace.rows[4].gone.push_back("event.ferry");
    AnalysisConfig config = cut_by({"obs.place"});
    config.accept_inside  = 0.6;
    const ConditionChoice choice =
        propose(trace, {"market", "market", "harbor", "harbor", "harbor", "market"}, "harbor", config);
    ASSERT_FALSE(choice.candidates.empty());
    EXPECT_EQ(choice.candidates[0].fit.inside_hit, 20u);   // 20 of 30; row 4 is Unknown
    EXPECT_EQ(choice.candidates[0].fit.inside_total, 30u);
    EXPECT_EQ(choice.candidates[0].fit.outside_hit, 0u);
    EXPECT_TRUE(choice.candidates[0].accepted);
}

TEST(SituationCondition, AMarkIsTheSecondChoiceAndProvisional) {
    // Host facts say nothing. page.index moves on row 2 and row 5.
    // seen  market market harbor harbor harbor boathouse
    // page  1      1      2      3      3      4
    Trace trace = rows(6);
    observe::set_mark(trace, "page.index", {1, 1, 2, 3, 3, 4});
    const std::vector<std::string> places = {"market", "market", "harbor", "harbor", "harbor", "boathouse"};
    const ConditionChoice harbor = propose(trace, places, "harbor");
    ASSERT_EQ(method(harbor), "marker");
    EXPECT_TRUE(harbor.choice()->provisional);
    EXPECT_EQ(to_json(harbor.choice()->when), R"({"fact":"page.index","op":"in","value":{"from":2,"to":4}})");
    EXPECT_EQ(harbor.choice()->fit.inside_hit, 30u);
    EXPECT_EQ(harbor.choice()->fit.outside_hit, 0u);
    const ConditionChoice last = propose(trace, places, "boathouse");
    ASSERT_EQ(method(last), "marker");
    EXPECT_EQ(to_json(last.choice()->when), R"({"fact":"page.index","op":"ge","value":4})");
}

TEST(SituationCondition, ASituationThatComesBackHasOneRangePerVisit) {
    Trace trace = rows(6);
    observe::set_mark(trace, "page.index", {1, 1, 2, 2, 3, 3});
    const ConditionChoice harbor =
        propose(trace, {"harbor", "harbor", "market", "market", "harbor", "harbor"}, "harbor");
    ASSERT_EQ(method(harbor), "marker");
    EXPECT_EQ(to_json(harbor.choice()->when),
              R"({"any":[{"fact":"page.index","op":"in","value":{"from":1,"to":2}},{"fact":"page.index","op":"ge","value":3}]})");
    EXPECT_EQ(harbor.choice()->fit.inside_hit, 40u);
    EXPECT_EQ(harbor.choice()->fit.outside_hit, 0u);
}

TEST(SituationCondition, AMarkThatIsAlsoPublishedAsAFactStaysAMark) {
    Trace trace = rows(4);
    observe::set_mark(trace, "page.index", {1, 1, 2, 2});
    observe::set_number(trace, "page.index", {1, 1, 2, 2});
    const ConditionChoice choice = propose(trace, {"market", "market", "harbor", "harbor"}, "harbor");
    ASSERT_EQ(method(choice), "marker");
    EXPECT_TRUE(choice.choice()->provisional);
}

TEST(SituationCondition, AMarkThatStandsStillOrGoesBackCannotSayIt) {
    const std::vector<std::string> places = {"market", "market", "harbor", "harbor"};
    Trace still = rows(4);
    observe::set_mark(still, "page.index", {1, 1, 1, 1});
    EXPECT_EQ(method(propose(still, places, "harbor")), "none");
    Trace back = rows(4);
    observe::set_mark(back, "page.index", {5, 5, 2, 2});
    EXPECT_EQ(method(propose(back, places, "harbor")), "none");
}

TEST(SituationCondition, WhatNothingCanSayIsListedAsAMissingFact) {
    // Neither facts nor marks. The rain layer has the host's word for the place, but not for the rain.
    Trace trace = rows(6);
    observe::set_text(trace, "area.name", {"quay", "quay", "quay", "quay", "quay", "quay"});
    observe::set_mark(trace, "page.index", {1, 1, 1, 1, 1, 1});
    std::vector<Observation> cards = place_cards({"harbor", "harbor", "harbor", "harbor", "harbor", "harbor"});
    for (std::size_t i = 0; i < cards.size(); ++i) cards[i].weather = i >= 2 && i < 4 ? "rain" : "none";
    const AnalysisConfig config       = cut_by({"obs.weather"});
    const Segmentation   segmentation = segment_trace(trace, cards, config);
    const Drafts         drafts = draft_situations(trace, cards, segmentation, observe::words(), config, "");
    ASSERT_EQ(drafts.situations.size(), 1u);   // "none" makes no situation
    EXPECT_EQ(drafts.situations[0].id, "rain");
    EXPECT_EQ(method(drafts.situations[0].condition), "none");
    EXPECT_FALSE(drafts.situations[0].definition.has_when);
    ASSERT_EQ(drafts.missing.size(), 1u);
    EXPECT_EQ(drafts.missing[0].observed, "obs.weather");
    EXPECT_TRUE(drafts.missing[0].value == FactState{Value::text("rain")});
    EXPECT_EQ(drafts.missing[0].situations, std::vector<std::string>{"rain"});
}

TEST(SituationCondition, OnlyTheListedFactsAreUsed) {
    Trace trace = rows(4);
    observe::set_text(trace, "area.name", {"town", "town", "quay", "quay"});
    observe::set_number(trace, "player.x", {1, 2, 3, 4});
    AnalysisConfig config            = cut_by({"obs.place"});
    config.layers[0].condition_facts = {"area.name"};
    const ConditionChoice choice = propose(trace, {"market", "market", "harbor", "harbor"}, "harbor", config);
    ASSERT_EQ(choice.candidates.size(), 1u);
    EXPECT_EQ(to_json(choice.candidates[0].when), R"({"all":[{"fact":"area.name","op":"eq","value":"quay"}]})");
}

TEST(SituationCondition, WithoutAnOutsideOnlyConstantWordsAreKept) {
    Trace trace = rows(3);
    observe::set_text(trace, "area.name", {"quay", "quay", "quay"});
    observe::set_number(trace, "clock.hour", {21, 22, 23});
    const ConditionChoice choice = propose(trace, {"harbor", "harbor", "harbor"}, "harbor");
    ASSERT_EQ(method(choice), "facts");
    EXPECT_EQ(to_json(choice.choice()->when), R"({"all":[{"fact":"area.name","op":"eq","value":"quay"}]})");
    EXPECT_EQ(choice.choice()->fit.outside_total, 0u);
}
