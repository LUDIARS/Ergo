// ergo_situation_observe - the check of observation cards (U-2).

#include "gtest/gtest.h"

#include "ergo/situation/observation.h"
#include "observe_fixture.h"

#include <string>
#include <vector>

using namespace ergo::situation;

namespace {

/// A good card for the moment t with `extra` members added (", ..." form).
std::string card(int t, const std::string& extra = "") {
    const ShotRef shot = observe::shot_at(static_cast<std::uint64_t>(t));
    return R"({"schema":"ergo-situation-observation-v1","t":)" + std::to_string(t) + R"(,"shot":")" + shot.file +
           R"(","shot_hash":")" + shot.hash + R"(","observer":{"kind":"hand","model":"none","prompt":"obs-1"})" +
           extra + "}\n";
}

ObservationSet read(const std::string& text) { return parse_observations(text, observe::words(), observe::rows(4)); }

/// "code member" of the only reason a card was not taken for; "taken" when it was.
std::string verdict(const std::string& extra) {
    const ObservationSet result = read(card(0, extra));
    if (result.rejected.empty()) return result.cards.size() == 1 ? "taken" : "lost";
    if (result.rejected[0].reasons.size() != 1) return std::to_string(result.rejected[0].reasons.size()) + " reasons";
    if (!result.cards.empty()) return "taken and rejected";
    return result.rejected[0].reasons[0].code + " " + result.rejected[0].reasons[0].path;
}

} // namespace

TEST(SituationObservation, ReadsEveryMember) {
    const std::string text = card(10,
        R"(,"place":{"value":"harbor","indoor":false},"time":{"value":"night"},"weather":{"value":"none"},)"
        R"("light":{"level":"dim","source":["street_lamp","moon"],"tone":"cool"},)"
        R"("subjects":[{"kind":"person","count":2},{"kind":"crane"}],"activity":{"value":"walk"},)"
        R"("tension":{"value":4},"mood":["quiet","lonely"],"sound_sources":["waves"],)"
        R"("ui":{"text_window":true,"menu":false},"confidence":{"place":0.9,"time":0.4},"note":"free text")");
    const ObservationSet one = read(text);
    ASSERT_EQ(one.cards.size(), 1u);
    EXPECT_TRUE(one.warnings.empty());
    const Observation& seen = one.cards[0];
    EXPECT_EQ(seen.t, 10u);
    EXPECT_EQ(seen.place, "harbor");
    EXPECT_TRUE(seen.has_indoor);
    EXPECT_FALSE(seen.indoor);
    EXPECT_EQ(seen.time, "night");
    EXPECT_EQ(seen.weather, "none");
    EXPECT_EQ(seen.light_level, "dim");
    EXPECT_EQ(seen.light_source.size(), 2u);
    ASSERT_EQ(seen.subjects.size(), 2u);
    EXPECT_EQ(seen.subjects[0].count, 2);
    EXPECT_EQ(seen.subjects[1].count, 0);
    EXPECT_EQ(seen.tension, 4);
    EXPECT_EQ(seen.mood.size(), 2u);
    EXPECT_TRUE(seen.ui.at("text_window"));
    EXPECT_DOUBLE_EQ(seen.confidence_of("time"), 0.4);
    EXPECT_DOUBLE_EQ(seen.confidence_of("weather"), 1.0);   // not stated is not "low"
    EXPECT_EQ(seen.observer_kind, "hand");
}

TEST(SituationObservation, RefusesWordsOutsideTheVocabulary) {
    EXPECT_EQ(verdict(R"(,"place":{"value":"dockyard"})"), "OBS-C02 place.value");
    EXPECT_EQ(verdict(R"(,"time":{"value":"harbor"})"), "OBS-C02 time.value");   // a word, but of another group
    EXPECT_EQ(verdict(R"(,"light":{"source":["moon","candle"]})"), "OBS-C02 light.source[1]");
    EXPECT_EQ(verdict(R"(,"subjects":[{"kind":"robot"}])"), "OBS-C02 subjects[0].kind");
    EXPECT_EQ(verdict(R"(,"mood":["sleepy"])"), "OBS-C02 mood[0]");
    EXPECT_EQ(verdict(R"(,"sound_sources":["thunder"])"), "OBS-C02 sound_sources[0]");
}

TEST(SituationObservation, AWordCanBelongToTwoGroups) {
    EXPECT_EQ(verdict(R"(,"weather":{"value":"rain"},"sound_sources":["rain"])"), "taken");
}

TEST(SituationObservation, OtherIsAlwaysAccepted) {
    EXPECT_EQ(verdict(R"(,"place":{"value":"other"},"mood":["other"],"note":"a lighthouse")"), "taken");
}

TEST(SituationObservation, RefusesWrongTypes) {
    EXPECT_EQ(verdict(R"(,"place":"harbor")"), "OBS-C03 place");
    EXPECT_EQ(verdict(R"(,"place":{"value":3})"), "OBS-C03 place.value");
    EXPECT_EQ(verdict(R"(,"place":{"value":"harbor","indoor":"no"})"), "OBS-C03 place.indoor");
    EXPECT_EQ(verdict(R"(,"tension":{"value":"high"})"), "OBS-C03 tension.value");
    EXPECT_EQ(verdict(R"(,"mood":"quiet")"), "OBS-C03 mood");
    EXPECT_EQ(verdict(R"(,"ui":{"menu":1})"), "OBS-C03 ui.menu");
    EXPECT_EQ(verdict(R"(,"confidence":{"place":"sure"})"), "OBS-C03 confidence.place");
    EXPECT_EQ(verdict(R"(,"note":5)"), "OBS-C03 note");
}

TEST(SituationObservation, RefusesValuesOutOfRange) {
    EXPECT_EQ(verdict(R"(,"tension":{"value":5})"), "OBS-C04 tension.value");
    EXPECT_EQ(verdict(R"(,"tension":{"value":-1})"), "OBS-C04 tension.value");
    EXPECT_EQ(verdict(R"(,"tension":{"value":1.5})"), "OBS-C04 tension.value");
    EXPECT_EQ(verdict(R"(,"confidence":{"place":1.01})"), "OBS-C04 confidence.place");
    EXPECT_EQ(verdict(R"(,"mood":["quiet","lonely","lively","uneasy"])"), "OBS-C04 mood");
    EXPECT_EQ(verdict(R"(,"subjects":[{"kind":"person","count":0}])"), "OBS-C04 subjects[0].count");
}

TEST(SituationObservation, NamesEveryBadMemberOfACard) {
    const ObservationSet result =
        read(card(0, R"(,"place":{"value":"dockyard"},"tension":{"value":9},"mood":"quiet")") + card(10));
    ASSERT_EQ(result.rejected.size(), 1u);
    EXPECT_EQ(result.rejected[0].line, 1u);
    ASSERT_EQ(result.rejected[0].reasons.size(), 3u);
    EXPECT_EQ(result.rejected[0].reasons[0].path, "place.value");
    EXPECT_EQ(result.rejected[0].reasons[1].path, "tension.value");
    EXPECT_EQ(result.rejected[0].reasons[2].path, "mood");
    EXPECT_EQ(result.cards.size(), 1u);   // the other card is not affected
}

TEST(SituationObservation, NeedsItsMomentAndItsObserver) {
    const auto reasons = [](const std::string& line) {
        std::string text;
        for (const RejectedCard& rejected : read(line).rejected) {
            for (const Finding& reason : rejected.reasons) text += reason.code + " " + reason.path + ";";
        }
        return text;
    };
    EXPECT_EQ(reasons("not json\n"), "OBS-C01 ;");
    EXPECT_EQ(reasons(R"({"schema":"something"})"), "OBS-C01 schema;");
    EXPECT_EQ(reasons(R"({"schema":"ergo-situation-observation-v1"})"), "OBS-C05 shot;OBS-C05 t;OBS-C05 observer;");
    EXPECT_EQ(reasons(card(70)), "OBS-C06 t;");   // the trace ends at 30
    std::string other_shot = card(0);
    other_shot.replace(other_shot.find("shots/0.png"), 11, "shots/9.png");
    EXPECT_EQ(reasons(other_shot), "OBS-C06 shot;");
    std::string old_version = card(0);
    old_version.replace(old_version.find("hash-0"), 6, "hash-X");
    EXPECT_EQ(reasons(old_version), "OBS-C06 shot_hash;");
    EXPECT_EQ(reasons(card(0) + card(0)), "OBS-C07 t;");
}

TEST(SituationObservation, RefusesAShotOutsideTheTraceDir) {
    std::string line = card(0);
    line.replace(line.find("shots/0.png"), 11, "../../secret.png");
    const ObservationSet result = read(line);
    EXPECT_TRUE(result.cards.empty());
    ASSERT_EQ(result.rejected.size(), 1u);
    EXPECT_EQ(result.rejected[0].reasons[0].code, "OBS-C06");
    EXPECT_EQ(result.rejected[0].reasons[0].path, "shot");
}

TEST(SituationObservation, UnknownMembersAndAMissingHashAreOnlyWarnings) {
    std::string line = card(0, R"(,"smell":"salt")");
    const std::string hash = R"(,"shot_hash":")" + observe::shot_at(0).hash + "\"";
    line.erase(line.find(hash), hash.size());
    const ObservationSet result = read(line);
    EXPECT_EQ(result.cards.size(), 1u);
    ASSERT_EQ(result.warnings.size(), 2u);
    EXPECT_EQ(result.warnings[0].code, "OBS-W02");
    EXPECT_EQ(result.warnings[1].code, "OBS-W01");
}

TEST(SituationObservation, CardsComeOutInTheOrderOfTime) {
    const ObservationSet result = read(card(30) + "\n" + card(0) + card(20));
    ASSERT_EQ(result.cards.size(), 3u);
    EXPECT_EQ(result.cards[0].t, 0u);
    EXPECT_EQ(result.cards[1].t, 20u);
    EXPECT_EQ(result.cards[2].t, 30u);
}

TEST(SituationVocabulary, ReadsTagsAndSkipsWhatItDoesNotKnow) {
    Vocabulary           words;
    std::vector<Finding> findings;
    ASSERT_TRUE(parse_vocabulary(R"({"schema":"clio-vocabulary-v1","version":"1","extra":true,"tags":[
        {"tag":"harbor","groups":["place"],"aliases":["port"],"label":"Harbor","added_by":"human"},
        {"tag":"rain","groups":["weather","sound_source"]}]})", words, findings));
    EXPECT_TRUE(words.has("place", "harbor"));
    EXPECT_FALSE(words.has("place", "port"));   // an alias is not a tag
    EXPECT_FALSE(words.has("time", "harbor"));
    EXPECT_TRUE(words.has("weather", "rain"));
    EXPECT_TRUE(words.has("sound_source", "rain"));
    EXPECT_EQ(words.label("harbor"), "Harbor");
    EXPECT_EQ(words.label("rain"), "rain");
    EXPECT_FALSE(parse_vocabulary(R"({"schema":"clio-vocabulary-v1","tags":[{"tag":"harbor"}]})", words, findings));
    EXPECT_FALSE(parse_vocabulary("[]", words, findings));
    EXPECT_EQ(findings.size(), 2u);
}
