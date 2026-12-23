// ergo_situation - loading, the static checks (SIT-C01 .. SIT-C09), the round trip of a
// definition and the shipping pack.

#include "gtest/gtest.h"

#include "ergo/situation/load.h"
#include "ergo/situation/runtime.h"
#include "harbor_fixture.h"

#include <string>
#include <vector>

using namespace ergo::situation;

namespace {

const char* kStageNight = R"JSON({
  "schema": "ergo-situation-stage-v1", "id": "harbor-night/pier", "situation": "harbor-night",
  "title": "Night, on the pier",
  "scenes": [{"file": "harbor_base.scene.json"}, {"file": "night/pier.scene.json"}],
  "cast": [{"scene": "dock", "active": true, "actors": {"lamp": true, "gull": false}}],
  "blackboard": {"clock.hour": 23, "story.chapter": "two"},
  "facts": {"area.name": "harbor", "clock.hour": 23},
  "camera": {"scene": "pier", "pos": [0, 1.6, -4], "target": [0, 1.2, 0], "fov_deg": 50},
  "assets": ["asset:harbor-night/ambience"],
  "locator": {"chapter": 2, "label": "pier"},
  "pin": true
})JSON";

LoadResult load_with(const std::string& path, const std::string& text) {
    std::vector<MemoryFile> files = harbor::files();
    harbor::put(files, path, text);
    return load_set_from_memory(files);
}

LoadResult load_definition(const std::string& text) {
    return load_with("situations/extra.situation.json", text);
}

std::string active(const Runtime& runtime, const std::string& layer) {
    for (const LayerSnapshot& item : runtime.snapshot().layers) {
        if (item.layer == layer) return item.active;
    }
    return "?";
}

} // namespace

TEST(SituationLoad, ReadsEveryPartOfTheSet) {
    const LoadResult loaded = load_with("stages/harbor-night__pier.stage.json", kStageNight);
    EXPECT_FALSE(has_errors(loaded.findings));
    ASSERT_TRUE(loaded.ok());
    const Set& set = *loaded.set;
    EXPECT_TRUE(set.unit == Unit::Tick);
    ASSERT_EQ(set.layers.size(), 3u);
    EXPECT_EQ(set.layers[0].id, "place");
    EXPECT_EQ(set.layer_index("event"), 2);
    EXPECT_EQ(set.layer_index("nowhere"), -1);
    EXPECT_EQ(set.exit_hold, 1);
    EXPECT_DOUBLE_EQ(set.in_ms, 400.0);
    EXPECT_EQ(set.keys.size(), 4u);
    EXPECT_EQ(set.facts.size(), 4u);

    const KeyDef* exposure = set.find_key("look.exposure");
    ASSERT_TRUE(exposure != nullptr);
    EXPECT_TRUE(exposure->blend == Blend::Linear);
    EXPECT_TRUE(exposure->has_min);
    EXPECT_DOUBLE_EQ(exposure->min, -4.0);

    const Definition* night = set.find_definition("harbor-night");
    ASSERT_TRUE(night != nullptr);
    EXPECT_EQ(night->layer, "place");
    EXPECT_EQ(night->priority, 10);
    EXPECT_TRUE(night->has_when);
    EXPECT_TRUE(night->has_exit_hold);
    EXPECT_DOUBLE_EQ(night->in_ms, 800.0);
    ASSERT_EQ(night->needs.size(), 1u);
    EXPECT_EQ(night->needs[0].asset, "asset:harbor-night/ambience");
    EXPECT_EQ(night->values.size(), 3u);

    ASSERT_EQ(loaded.lock->entries.size(), 3u);
    const LockEntry* ambience = loaded.lock->find("asset:harbor-night/ambience");
    ASSERT_TRUE(ambience != nullptr);
    EXPECT_TRUE(ambience->state == LockState::Resolved);
    EXPECT_EQ(ambience->file, "audio/harbor_night_loop.bin");
    EXPECT_TRUE(loaded.lock->find("asset:harbor-night/look")->state == LockState::Missing);

    const StageRecipe* stage = set.find_stage("harbor-night/pier");
    ASSERT_TRUE(stage != nullptr);
    EXPECT_EQ(stage->situation, "harbor-night");
    ASSERT_EQ(stage->scenes.size(), 2u);
    EXPECT_EQ(stage->scenes[1], "night/pier.scene.json");
    ASSERT_EQ(stage->cast.size(), 1u);
    EXPECT_TRUE(stage->cast[0].has_active);
    EXPECT_EQ(stage->cast[0].actors.size(), 2u);
    EXPECT_EQ(stage->blackboard.size(), 2u);
    EXPECT_TRUE(stage->has_camera);
    EXPECT_DOUBLE_EQ(stage->camera.pos[1], 1.6);
    EXPECT_TRUE(stage->has_assets);
    EXPECT_FALSE(stage->locator_json.empty());
    EXPECT_TRUE(stage->pin);
}

TEST(SituationLoad, StageRecipeRoundTrips) {
    StageRecipe first;
    std::string err;
    ASSERT_TRUE(parse_stage_recipe(kStageNight, first, err));
    StageRecipe again;
    ASSERT_TRUE(parse_stage_recipe(to_json(first), again, err));
    EXPECT_EQ(to_json(first), to_json(again));
    EXPECT_TRUE(first.camera == again.camera);
    EXPECT_EQ(again.locator_json, first.locator_json);
    EXPECT_EQ(stage_file_name("harbor-night/pier"), "harbor-night__pier.stage.json");

    // Refused shapes and limits.
    StageRecipe out;
    EXPECT_FALSE(parse_stage_recipe(R"({"schema":"ergo-situation-stage-v1","id":"Bad Id"})", out, err));
    EXPECT_FALSE(parse_stage_recipe(R"({"schema":"other","id":"x"})", out, err));
    EXPECT_FALSE(parse_stage_recipe(R"({"schema":"ergo-situation-stage-v1","id":"x","scenes":[{}]})", out, err));
    EXPECT_FALSE(parse_stage_recipe(
        R"({"schema":"ergo-situation-stage-v1","id":"x","camera":{"scene":"s","pos":[0,0],"target":[0,0,0]}})",
        out, err));
    std::string many = R"({"schema":"ergo-situation-stage-v1","id":"x","scenes":[)";
    for (std::size_t i = 0; i <= kMaxRecipeScenes; ++i) {
        many += std::string(i ? "," : "") + "{\"file\":\"s" + std::to_string(i) + ".scene.json\"}";
    }
    EXPECT_FALSE(parse_stage_recipe(many + "]}", out, err));
}

TEST(SituationLoad, ContainedPathsOnly) {
    EXPECT_TRUE(is_contained_relative_path("harbor.scene.json"));
    EXPECT_TRUE(is_contained_relative_path("night/pier.scene.json"));
    EXPECT_FALSE(is_contained_relative_path(""));
    EXPECT_FALSE(is_contained_relative_path("../outside.json"));
    EXPECT_FALSE(is_contained_relative_path("night/../../outside.json"));
    EXPECT_FALSE(is_contained_relative_path("/etc/passwd"));
    EXPECT_FALSE(is_contained_relative_path("C:/secret.json"));
    EXPECT_FALSE(is_contained_relative_path("night\\pier.scene.json"));
    EXPECT_FALSE(is_contained_relative_path("night//pier.scene.json"));
    EXPECT_FALSE(is_contained_relative_path("./pier.scene.json"));
    EXPECT_FALSE(is_contained_relative_path("night/"));

    EXPECT_TRUE(is_valid_id("harbor-night"));
    EXPECT_FALSE(is_valid_id("-harbor"));
    EXPECT_FALSE(is_valid_id("Harbor"));
    EXPECT_FALSE(is_valid_id(std::string(65, 'a')));
    EXPECT_TRUE(is_valid_recipe_id("harbor-night/pier"));
    EXPECT_FALSE(is_valid_recipe_id("harbor-night/"));
    EXPECT_FALSE(is_valid_recipe_id("a/b/c"));
}

// --- SIT-C01 .. C09: one small broken set per code -----------------------------------------

TEST(SituationCheck, C01DuplicateIdAndUnknownLayer) {
    // The same id in a second file.
    const LoadResult twice = load_definition(harbor::rain_json());
    EXPECT_TRUE(harbor::has_code(twice.findings, "SIT-C01", "rain"));
    EXPECT_FALSE(twice.ok());

    const LoadResult layer = load_definition(
        R"({"schema":"ergo-situation-v1","id":"extra","layer":"sky","priority":1,
            "when":{"fact":"event.ferry","op":"eq","value":true}})");
    EXPECT_TRUE(harbor::has_code(layer.findings, "SIT-C01", "extra"));
    EXPECT_FALSE(layer.ok());

    const LoadResult bad_id = load_definition(
        R"({"schema":"ergo-situation-v1","id":"Extra One","layer":"event","priority":1,
            "when":{"fact":"event.ferry","op":"eq","value":true}})");
    EXPECT_TRUE(harbor::has_code(bad_id.findings, "SIT-C01"));
    EXPECT_FALSE(bad_id.ok());
}

TEST(SituationCheck, C02KeyProblems) {
    const std::string head = R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","priority":7,
        "when":{"fact":"event.ferry","op":"eq","value":true},"channels":{"look":{"values":)";
    const LoadResult unknown = load_definition(head + R"({"look.unknown":1}}}})");
    EXPECT_TRUE(harbor::has_code(unknown.findings, "SIT-C02", "extra"));
    EXPECT_FALSE(unknown.ok());
    const LoadResult type = load_definition(head + R"({"look.exposure":"dark"}}}})");
    EXPECT_TRUE(harbor::has_code(type.findings, "SIT-C02", "extra"));
    const LoadResult range = load_definition(head + R"({"look.exposure":9}}}})");
    EXPECT_TRUE(harbor::has_code(range.findings, "SIT-C02", "extra"));
    const LoadResult fine = load_definition(head + R"({"look.exposure":4}}}})");
    EXPECT_FALSE(harbor::has_code(fine.findings, "SIT-C02"));
    EXPECT_TRUE(fine.ok());

    // A linear blend on a string key.
    const LoadResult linear = load_with("keys.json", R"({"schema":"ergo-situation-keys-v1","keys":[
        {"key":"look.exposure","channel":"look","type":"number","min":-4,"max":4,"default":0,"blend":"linear"},
        {"key":"look.lut","channel":"look","type":"string","default":"","blend":"linear"},
        {"key":"sound.bus.ambience.gain_db","channel":"sound","type":"number","default":0,"blend":"linear"},
        {"key":"fx.rain","channel":"look","type":"bool","default":false}]})");
    EXPECT_TRUE(harbor::has_code(linear.findings, "SIT-C02"));
    EXPECT_FALSE(linear.ok());
}

TEST(SituationCheck, C03ConditionShape) {
    const std::string head = R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","priority":7,"when":)";
    const LoadResult op = load_definition(head + R"({"fact":"event.ferry","op":"like","value":true}})");
    EXPECT_TRUE(harbor::has_code(op.findings, "SIT-C03", "extra"));
    EXPECT_FALSE(op.ok());
    // The broken definition is still listed, so a tool can show and repair it.
    const Definition* extra = op.set->find_definition("extra");
    ASSERT_TRUE(extra != nullptr);
    EXPECT_TRUE(extra->when_invalid);
    EXPECT_FALSE(extra->has_when);
    EXPECT_FALSE(harbor::has_code(op.findings, "SIT-C07", "extra"));

    std::string deep = R"({"fact":"event.ferry","op":"eq","value":true})";
    for (std::size_t i = 0; i < kMaxConditionDepth; ++i) deep = "{\"not\":" + deep + "}";
    EXPECT_TRUE(harbor::has_code(load_definition(head + deep + "}").findings, "SIT-C03", "extra"));

    const LoadResult in_shape = load_definition(head + R"({"fact":"clock.hour","op":"in","value":{"from":1}}})");
    EXPECT_TRUE(harbor::has_code(in_shape.findings, "SIT-C03", "extra"));
    const LoadResult in_order = load_definition(head + R"({"fact":"clock.hour","op":"in","value":{"from":9,"to":2}}})");
    EXPECT_TRUE(harbor::has_code(in_order.findings, "SIT-C03", "extra"));
}

TEST(SituationCheck, C04UnknownFactOrOtherTypeIsAWarning) {
    const std::string head = R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","priority":7,"when":)";
    const LoadResult unknown = load_definition(head + R"({"fact":"tide.level","op":"gt","value":2}})");
    EXPECT_TRUE(harbor::has_code(unknown.findings, "SIT-C04", "extra"));
    EXPECT_TRUE(unknown.ok());   // a warning does not stop the set
    const LoadResult type = load_definition(head + R"({"fact":"area.name","op":"gt","value":2}})");
    EXPECT_TRUE(harbor::has_code(type.findings, "SIT-C04", "extra"));
    EXPECT_TRUE(type.ok());
    EXPECT_FALSE(harbor::has_code(harbor::load().findings, "SIT-C04"));
}

TEST(SituationCheck, C05SamePriorityInALayerIsAWarning) {
    const LoadResult loaded = harbor::load();
    // harbor-day and harbor-night share priority 10 on `place`: reported once, on the later id.
    EXPECT_TRUE(harbor::has_code(loaded.findings, "SIT-C05", "harbor-night"));
    EXPECT_FALSE(harbor::has_code(loaded.findings, "SIT-C05", "rain"));
    EXPECT_TRUE(loaded.ok());
}

TEST(SituationCheck, C06UnresolvedNeedIsAWarning) {
    const std::string head = R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","priority":7,
        "when":{"fact":"event.ferry","op":"eq","value":true},"needs":[)";
    const LoadResult absent = load_definition(head + R"({"id":"a","asset":"asset:extra/none","kind":"sound.se"}]})");
    EXPECT_TRUE(harbor::has_code(absent.findings, "SIT-C06", "extra"));
    EXPECT_TRUE(absent.ok());
    const LoadResult missing = load_definition(head + R"({"id":"a","asset":"asset:harbor-night/look"}]})");
    EXPECT_TRUE(harbor::has_code(missing.findings, "SIT-C06", "extra"));
    EXPECT_FALSE(harbor::has_code(harbor::load().findings, "SIT-C06"));

    // Without a lock table the needs cannot be checked: no warning, and nothing resolved.
    std::vector<MemoryFile> files = harbor::files();
    for (auto it = files.begin(); it != files.end(); ++it) {
        if (it->path == "assets.lock.json") {
            files.erase(it);
            break;
        }
    }
    const LoadResult no_lock = load_set_from_memory(files);
    EXPECT_TRUE(no_lock.ok());
    EXPECT_TRUE(no_lock.lock->entries.empty());
}

TEST(SituationCheck, C07NoWhenIsAWarning) {
    const LoadResult loaded =
        load_definition(R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","priority":7})");
    EXPECT_TRUE(harbor::has_code(loaded.findings, "SIT-C07", "extra"));
    EXPECT_TRUE(loaded.ok());
}

TEST(SituationCheck, C08RecipeProblems) {
    const LoadResult unknown = load_with("stages/lost.stage.json",
        R"({"schema":"ergo-situation-stage-v1","id":"lost","situation":"nowhere"})");
    EXPECT_TRUE(harbor::has_code(unknown.findings, "SIT-C08", "lost"));
    EXPECT_FALSE(unknown.ok());

    const LoadResult outside = load_with("stages/out.stage.json",
        R"({"schema":"ergo-situation-stage-v1","id":"out","situation":"rain",
            "scenes":[{"file":"../../outside.scene.json"}]})");
    EXPECT_TRUE(harbor::has_code(outside.findings, "SIT-C08", "out"));
    EXPECT_FALSE(outside.ok());

    // An asset file that leaves the asset root.
    const LoadResult lock = load_with("assets.lock.json", R"({"schema":"ergo-situation-assets-lock-v1","entries":[
        {"asset":"asset:harbor-night/ambience","kind":"sound.ambience","state":"resolved","file":"../loop.bin"}]})");
    EXPECT_TRUE(harbor::has_code(lock.findings, "SIT-C08", "asset:harbor-night/ambience"));
    EXPECT_FALSE(lock.ok());
}

TEST(SituationCheck, C09LimitsBrokenJsonAndSchema) {
    EXPECT_TRUE(harbor::has_code(load_definition("{ this is not json").findings, "SIT-C09"));
    EXPECT_FALSE(load_definition("{ this is not json").ok());
    EXPECT_TRUE(harbor::has_code(
        load_definition(R"({"schema":"ergo-situation-v9","id":"extra","layer":"event"})").findings, "SIT-C09"));
    EXPECT_TRUE(harbor::has_code(load_with("keys.json", "[]").findings, "SIT-C09"));

    // A file over 1 MiB is not parsed.
    std::string big = R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","x_pad":")";
    big += std::string(kMaxSetFileBytes, 'a') + "\"}";
    const LoadResult large = load_definition(big);
    EXPECT_TRUE(harbor::has_code(large.findings, "SIT-C09"));
    EXPECT_TRUE(large.set->find_definition("extra") == nullptr);

    // 17 layers.
    std::string layers = R"({"schema":"ergo-situation-set-v1","layers":[)";
    for (std::size_t i = 0; i <= kMaxLayers; ++i) {
        layers += std::string(i ? "," : "") + "{\"id\":\"l" + std::to_string(i) + "\"}";
    }
    EXPECT_TRUE(harbor::has_code(load_with("set.json", layers + "]}").findings, "SIT-C09"));

    // 65 condition nodes.
    std::string nodes;
    for (std::size_t i = 0; i < kMaxConditionNodes; ++i) {
        nodes += std::string(i ? "," : "") + R"({"fact":"event.ferry","op":"exists"})";
    }
    const LoadResult many = load_definition(
        R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","when":{"all":[)" + nodes + "]}}");
    EXPECT_TRUE(harbor::has_code(many.findings, "SIT-C09", "extra"));

    // A hold outside 0..100000.
    const LoadResult hold = load_definition(
        R"({"schema":"ergo-situation-v1","id":"extra","layer":"event","enter":{"hold":-1},
            "when":{"fact":"event.ferry","op":"eq","value":true}})");
    EXPECT_TRUE(harbor::has_code(hold.findings, "SIT-C09", "extra"));

    // No set.json at all.
    EXPECT_TRUE(harbor::has_code(load_set_from_memory({}).findings, "SIT-C09"));
    EXPECT_FALSE(load_set_from_memory({}).ok());
}

TEST(SituationCheck, ASetWithAnErrorDoesNotDriveARuntime) {
    const LoadResult broken = load_definition(harbor::rain_json());   // SIT-C01
    ASSERT_FALSE(broken.ok());
    Runtime runtime(broken.set, broken.lock);
    Facts   facts = harbor::facts_at(23);
    runtime.tick(facts, 16);
    EXPECT_TRUE(runtime.set() == nullptr);
    EXPECT_TRUE(runtime.directive().values.empty());
}

TEST(SituationCheck, SealSetMarksASetBuiltInCode) {
    Set set;
    set.layers.push_back({"place", "Place"});
    KeyDef key;
    key.key   = "look.exposure";
    key.type  = ValueType::Number;
    key.def   = Value::number(0);
    key.blend = Blend::Linear;
    set.keys.push_back(key);
    Definition def;
    def.id    = "calm";
    def.layer = "place";
    def.values.push_back({"look", "look.exposure", Value::number(1)});
    set.definitions.push_back(def);
    EXPECT_FALSE(set.usable());
    const std::vector<Finding> findings = seal_set(set);
    EXPECT_FALSE(has_errors(findings));
    EXPECT_TRUE(harbor::has_code(findings, "SIT-C07", "calm"));
    EXPECT_TRUE(set.usable());

    set.definitions[0].layer = "sky";
    EXPECT_TRUE(has_errors(seal_set(set)));
    EXPECT_FALSE(set.usable());
}

// --- round trip and shipping pack ----------------------------------------------------------

TEST(SituationLoad, DefinitionRoundTripKeepsUnknownMembers) {
    Definition           first;
    std::vector<Finding> findings;
    ASSERT_TRUE(parse_definition(harbor::night_json(), first, findings));
    EXPECT_TRUE(findings.empty());
    const std::string written = to_json(first);
    // `describe` and the unknown member survive.
    EXPECT_TRUE(written.find("\"describe\"") != std::string::npos);
    EXPECT_TRUE(written.find("Night at the harbor, one person, quiet") != std::string::npos);
    EXPECT_TRUE(written.find("\"x_note\":\"kept verbatim\"") != std::string::npos);

    Definition again;
    ASSERT_TRUE(parse_definition(written, again, findings));
    EXPECT_EQ(to_json(again), written);
    EXPECT_EQ(again.id, first.id);
    EXPECT_EQ(again.priority, first.priority);
    EXPECT_EQ(to_json(again.when), to_json(first.when));
    EXPECT_EQ(again.values.size(), first.values.size());
    EXPECT_EQ(again.needs.size(), first.needs.size());

    // An edit made on the struct shows in the text, next to what was kept.
    again.priority = 42;
    again.values.push_back({"look", "fx.rain", Value::boolean(true)});
    const std::string edited = to_json(again);
    EXPECT_TRUE(edited.find("\"priority\":42") != std::string::npos);
    EXPECT_TRUE(edited.find("\"fx.rain\":true") != std::string::npos);
    EXPECT_TRUE(edited.find("\"x_note\":\"kept verbatim\"") != std::string::npos);

    EXPECT_FALSE(parse_definition("[]", again, findings));
}

TEST(SituationLoad, PackLeavesOutDescribeAndRunsTheSame) {
    const LoadResult loaded = load_with("stages/harbor-night__pier.stage.json", kStageNight);
    ASSERT_TRUE(loaded.ok());
    const std::string pack = export_set(*loaded.set, loaded.lock.get());

    // Nothing a tool or an AI wrote for people ships.
    EXPECT_TRUE(pack.find("describe") == std::string::npos);
    EXPECT_TRUE(pack.find("Night at the harbor") == std::string::npos);
    EXPECT_TRUE(pack.find("x_note") == std::string::npos);
    EXPECT_TRUE(pack.find("\"title\"") == std::string::npos);
    EXPECT_TRUE(pack.find("Harbor at night") == std::string::npos);
    EXPECT_TRUE(pack.find("stage") == std::string::npos);
    EXPECT_TRUE(pack.find("blackboard") == std::string::npos);
    // Unresolved rows of the lock do not ship; resolved ones do, without tags / by.
    EXPECT_TRUE(pack.find("asset:harbor-night/look") == std::string::npos);
    EXPECT_TRUE(pack.find("audio/harbor_night_loop.bin") != std::string::npos);
    EXPECT_TRUE(pack.find("\"by\"") == std::string::npos);
    EXPECT_TRUE(pack.find("\"tags\"") == std::string::npos);

    const LoadResult shipped = load_pack_from_memory(pack);
    EXPECT_FALSE(has_errors(shipped.findings));
    ASSERT_TRUE(shipped.ok());
    EXPECT_EQ(shipped.set->definitions.size(), loaded.set->definitions.size());
    EXPECT_TRUE(shipped.set->stages.empty());
    EXPECT_TRUE(shipped.set->facts.empty());
    // The pack is stable: exporting what was read gives the same text and the same hash.
    EXPECT_EQ(export_set(*shipped.set, shipped.lock.get()), pack);
    EXPECT_EQ(set_hash(*shipped.set, shipped.lock.get()), set_hash(*loaded.set, loaded.lock.get()));
    EXPECT_EQ(set_hash(*loaded.set, loaded.lock.get()).size(), 16u);

    // The same facts give the same situations and values from both.
    Runtime dev(loaded.set, loaded.lock);
    Runtime ship(shipped.set, shipped.lock);
    Facts   facts = harbor::facts_at(12);
    const double hours[] = {12, 20, 20, 3, 12, 12, 12};
    for (const double hour : hours) {
        facts.set("clock.hour", Value::number(hour));
        facts.set("weather.kind", Value::text(hour > 15 ? "rain" : "clear"));
        dev.tick(facts, 120);
        ship.tick(facts, 120);
        EXPECT_EQ(active(ship, "place"), active(dev, "place"));
        EXPECT_EQ(active(ship, "weather"), active(dev, "weather"));
        ASSERT_EQ(ship.directive().values.size(), dev.directive().values.size());
        for (std::size_t i = 0; i < dev.directive().values.size(); ++i) {
            EXPECT_EQ(ship.directive().values[i].key, dev.directive().values[i].key);
            EXPECT_TRUE(ship.directive().values[i].value == dev.directive().values[i].value);
        }
        ASSERT_EQ(ship.directive().needs.size(), dev.directive().needs.size());
        for (std::size_t i = 0; i < dev.directive().needs.size(); ++i) {
            EXPECT_EQ(ship.directive().needs[i].file, dev.directive().needs[i].file);
        }
    }

    EXPECT_FALSE(load_pack_from_memory("{}").ok());
    EXPECT_FALSE(load_pack_from_memory("not json").ok());
}
