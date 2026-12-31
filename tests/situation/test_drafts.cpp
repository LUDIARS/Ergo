// ergo_situation_observe - drafted definitions (U-6) and asset requests (U-10).

#include "gtest/gtest.h"

#include "ergo/situation/check.h"
#include "ergo/situation/drafts.h"
#include "ergo/situation/load.h"
#include "harbor_fixture.h"
#include "observe_fixture.h"

#include <algorithm>
#include <string>
#include <vector>

using namespace ergo::situation;

namespace {

/// harbor-night (rows 0..3), market-day (4..5), harbor-night again (6..7).
struct Walk {
    Trace                    trace = observe::rows(8);
    std::vector<Observation> cards = observe::place_cards(
        {"harbor", "harbor", "harbor", "harbor", "market", "market", "harbor", "harbor"});
    AnalysisConfig config = observe::cut_by({"obs.place", "obs.time"});

    Walk() {
        observe::set_text(trace, "area.name", {"harbor", "harbor", "harbor", "harbor", "town", "town", "harbor", "harbor"});
        for (std::size_t i = 0; i < cards.size(); ++i) {
            const bool   market = i == 4 || i == 5;
            Observation& card   = cards[i];
            card.time           = market ? "day" : "night";
            card.has_indoor     = true;
            card.activity       = "walk";
            card.has_tension    = true;
            card.tension        = i == 3 ? 2 : 1;
            card.mood           = market ? std::vector<std::string>{"lively"} : std::vector<std::string>{"quiet", "lonely"};
            card.light_level    = market ? "bright" : "dim";
            card.light_tone     = "cool";
            card.light_source   = {"street_lamp"};
            card.sound_sources  = market ? std::vector<std::string>{} : std::vector<std::string>{"waves"};
            card.subjects       = {{"person", 1}};
        }
        cards[1].sound_sources.push_back("gull");
        config.layers[0].assets = draftable_asset_kinds();
        config.bind             = {{"sound.ambience", {"sound", "ambience.bed"}},
                                   {"sound.sfx", {"sound", "sfx.*"}},
                                   {"sound.music", {"sound", "music.state"}},
                                   {"look.preset", {"look", "preset"}}};
    }

    Segmentation segments() const { return segment_trace(trace, cards, config); }
    Drafts drafts() const {
        return draft_situations(trace, cards, segments(), observe::words(), config, "run-01/");
    }
};

const SituationDraft* find(const Drafts& drafts, const std::string& id) {
    for (const SituationDraft& draft : drafts.situations) {
        if (draft.id == id) return &draft;
    }
    return nullptr;
}

const AssetRequest* find_asset(const Drafts& drafts, const std::string& id) {
    for (const AssetRequest& asset : drafts.assets) {
        if (asset.id == id) return &asset;
    }
    return nullptr;
}

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

} // namespace

TEST(SituationDrafts, TheSameValuesAreOneSituationHoweverOftenTheyComeBack) {
    const Drafts drafts = Walk().drafts();
    ASSERT_EQ(drafts.situations.size(), 2u);
    EXPECT_EQ(drafts.situations[0].id, "harbor-night");
    EXPECT_EQ(drafts.situations[1].id, "market-day");
    EXPECT_EQ(drafts.situations[0].segments, (std::vector<std::size_t>{0, 2}));
    // The condition is measured over both visits: 60 of 60 inside, 0 of 20 outside.
    ASSERT_TRUE(drafts.situations[0].condition.choice() != nullptr);
    EXPECT_EQ(drafts.situations[0].condition.choice()->fit.inside_hit, 60u);
    EXPECT_EQ(drafts.situations[0].condition.choice()->fit.outside_total, 20u);
}

TEST(SituationDrafts, DescribesWhatMostCardsSaw) {
    const Drafts          drafts = Walk().drafts();
    const SituationDraft* night  = find(drafts, "harbor-night");
    ASSERT_TRUE(night != nullptr);
    EXPECT_EQ(night->seen.cards, 6u);
    EXPECT_EQ(night->seen.tension.value, "1");
    EXPECT_EQ(night->seen.tension.count, 5u);
    // place 6/6, time 6/6, activity 6/6, tension 5/6; no weather was given: (3 + 5/6) / 4 = 0.9583
    EXPECT_DOUBLE_EQ(night->seen.agree(), 0.9583);
    const std::string json = to_json(night->definition);
    EXPECT_TRUE(contains(json, R"("place":"harbor")"));
    EXPECT_TRUE(contains(json, R"("time":"night")"));
    EXPECT_TRUE(contains(json, R"("mood":["lonely","quiet"])"));
    EXPECT_TRUE(contains(json, R"("tags":["outdoor","harbor","night","lonely","quiet"])"));
    EXPECT_TRUE(contains(json, R"("observations":6)"));
    EXPECT_FALSE(contains(json, "weather"));
}

TEST(SituationDrafts, PassTheCheckOfTheSetTheyAreFor) {
    const Drafts drafts = Walk().drafts();
    // As files of a situation dir, next to the harbor set's layers, keys and facts.
    std::vector<MemoryFile> files = {{"set.json", harbor::set_json()}, {"keys.json", harbor::keys_json()},
                                     {"facts.json", harbor::facts_json()}};
    for (const SituationDraft& draft : drafts.situations) {
        files.push_back({"situations/" + draft.id + ".situation.json", to_json(draft.definition)});
    }
    const LoadResult loaded = load_set_from_memory(files);
    EXPECT_FALSE(has_errors(loaded.findings));
    EXPECT_TRUE(loaded.ok());
    ASSERT_EQ(loaded.set->definitions.size(), 2u);
    EXPECT_TRUE(loaded.set->definitions[0].has_when);
    EXPECT_EQ(loaded.set->definitions[0].needs.size(), 4u);
}

TEST(SituationDrafts, DevelopmentNotesDoNotShip) {
    const Drafts drafts = Walk().drafts();
    const LoadResult frame = harbor::load();
    Set              set   = *frame.set;
    set.definitions.clear();
    for (const SituationDraft& draft : drafts.situations) set.definitions.push_back(draft.definition);
    EXPECT_FALSE(has_errors(seal_set(set)));
    const std::string pack = export_set(set, nullptr);
    EXPECT_TRUE(contains(pack, "harbor-night"));
    EXPECT_TRUE(contains(pack, "area.name"));
    for (const char* note : {"describe", "summary", "agree", "observations", "evidence", "shots/", "provisional",
                             "draft", "title"}) {
        EXPECT_FALSE(contains(pack, note));
    }
}

TEST(SituationDrafts, NothingGoingOnIsNoSituation) {
    Walk walk;
    for (std::size_t i = 0; i < walk.cards.size(); ++i) walk.cards[i].weather = i < 3 ? "none" : i < 6 ? "clear" : "rain";
    walk.config.layers[0].facts  = {"obs.weather"};
    walk.config.layers[0].assets = {};
    EXPECT_EQ(walk.drafts().situations.size(), 2u);   // clear and rain
    walk.config.layers[0].idle["obs.weather"] = {Value::text("none"), Value::text("clear")};
    const Drafts drafts = walk.drafts();
    ASSERT_EQ(drafts.situations.size(), 1u);
    EXPECT_EQ(drafts.situations[0].id, "rain");
    EXPECT_TRUE(drafts.assets.empty());
}

TEST(SituationDrafts, IdsAreValidAndUnique) {
    Trace trace = observe::rows(4);
    observe::set_text(trace, "area.name", {"North Quay", "north_quay", "北", ""});
    const AnalysisConfig config = observe::cut_by({"area.name"});
    const Drafts drafts = draft_situations(trace, {}, segment_trace(trace, {}, config), observe::words(), config, "");
    ASSERT_EQ(drafts.situations.size(), 3u);
    EXPECT_EQ(drafts.situations[0].id, "north-quay");
    EXPECT_EQ(drafts.situations[1].id, "north-quay-2");
    EXPECT_EQ(drafts.situations[2].id, "place");   // nothing an id can hold: the layer's name
    for (const SituationDraft& draft : drafts.situations) EXPECT_TRUE(is_valid_id(draft.id));
}

TEST(SituationAssets, HaveTheShapeOfTheDesign) {
    const Drafts        drafts   = Walk().drafts();
    const AssetRequest* ambience = find_asset(drafts, "harbor-night/ambience");
    ASSERT_TRUE(ambience != nullptr);
    EXPECT_EQ(to_json(*ambience), R"({
  "bind": {
    "channel": "sound",
    "key": "ambience.bed"
  },
  "constraints": {
    "license": ["owned", "cc0"],
    "loop": true,
    "min_seconds": 20
  },
  "evidence": ["run-01/shots/0.png", "run-01/shots/30.png", "run-01/shots/70.png"],
  "id": "harbor-night/ambience",
  "intent": "nightのharborの環境音。waves",
  "kind": "sound.ambience",
  "origin": "vlm",
  "schema": "clio-asset-request-v1",
  "tags": {
    "must": ["outdoor", "harbor"],
    "want": ["waves", "night", "lonely", "quiet"]
  }
}
)");
    EXPECT_EQ(asset_file_name(ambience->id), "harbor-night__ambience.asset.json");
}

TEST(SituationAssets, ASoundNowAndThenIsAnEffect) {
    const Drafts        drafts = Walk().drafts();
    const AssetRequest* gull   = find_asset(drafts, "harbor-night/sfx-gull");
    ASSERT_TRUE(gull != nullptr);
    EXPECT_EQ(gull->kind, "sound.sfx");
    EXPECT_EQ(gull->must, std::vector<std::string>{"gull"});
    EXPECT_FALSE(gull->loop);
    EXPECT_EQ(gull->bind.key, "sfx.gull");
    EXPECT_EQ(gull->evidence, std::vector<std::string>{"run-01/shots/10.png"});   // where it was seen
    EXPECT_TRUE(find_asset(drafts, "harbor-night/sfx-waves") == nullptr);
    EXPECT_TRUE(find_asset(drafts, "market-day/ambience") == nullptr);            // no source of sound was seen
}

TEST(SituationAssets, SeveralSituationsCanPointToTheSameRequest) {
    Walk walk;
    LayerRule tension;   // a second layer that asks for the look of the scene it happens in
    tension.layer                    = "weather";
    tension.facts                    = {"obs.tension"};
    tension.idle["obs.tension"]      = {Value::number(1)};
    tension.assets                   = {"look.preset"};
    walk.config.layers.push_back(tension);
    // Tension 2 on rows 2..3, which are harbor-night.
    walk.cards[2].tension = 2;
    const Drafts          drafts = walk.drafts();
    const SituationDraft* night  = find(drafts, "harbor-night");
    const SituationDraft* tense  = find(drafts, "tension-2");
    ASSERT_TRUE(night != nullptr);
    ASSERT_TRUE(tense != nullptr);
    ASSERT_EQ(tense->definition.needs.size(), 1u);
    EXPECT_EQ(tense->definition.needs[0].asset, "asset:harbor-night/look");
    const auto points_to_look = [](const Need& need) { return need.asset == "asset:harbor-night/look"; };
    EXPECT_TRUE(std::any_of(night->definition.needs.begin(), night->definition.needs.end(), points_to_look));
    // One request, although two situations and three segments point to it.
    EXPECT_EQ(std::count_if(drafts.assets.begin(), drafts.assets.end(),
                            [](const AssetRequest& asset) { return asset.kind == "look.preset"; }), 2);   // harbor-night, market-day
}
