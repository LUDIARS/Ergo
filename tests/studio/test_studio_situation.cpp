// The "situation" plugin (spec/feature/tool/situation.md): a profile without the setting, the
// routes that read the profile's three folders, and saving (the check refuses a wrong save and
// writes nothing). Paths and guards: test_studio_situation_guard.cpp. The running game:
// test_studio_situation_live.cpp. What the tab works out: test_studio_situation_model.cpp.
#include "situation_test_support.h"

#include <gtest/gtest.h>

#include <chrono>

using namespace ergo::studio;
using namespace situation_test;

// ---- a profile without the setting -------------------------------------------------------------

TEST(StudioSituation, ProfileWithoutSituationIsNotConfigured) {
    const Project   project("unset");
    SituationPlugin p(project.profiles(false), studio_test::quiet());

    const auto set = call(p, get("/api/set"));
    EXPECT_EQ(set.status, 200);
    const JsonValue body = parse(set.body);
    EXPECT_FALSE(body.find("configured")->as_bool());
    EXPECT_NE(text_at(body, "how").find("\"situation\""), std::string::npos);

    EXPECT_EQ(call(p, get("/api/check")).status, 409);
    EXPECT_EQ(call(p, get("/api/stages")).status, 409);
    EXPECT_EQ(call(p, post("/api/situation", R"({"definition": {"id": "x"}})")).status, 409);
    EXPECT_EQ(call(p, post("/api/export", "{}")).status, 409);

    const JsonValue health = parse(call(p, get("/api/health")).body);
    EXPECT_FALSE(health.find("configured")->as_bool());

    // No project open at all behaves the same.
    SituationPlugin none(std::make_shared<plugins::FixedProfiles>(plugins::ProfileSet{}), studio_test::quiet());
    EXPECT_FALSE(parse(call(none, get("/api/set")).body).find("configured")->as_bool());
}

TEST(StudioSituation, ProfileTextGivesTheThreeFolders) {
    const fs::path root = fresh_dir("profile");
    std::string    err;
    const auto     profile = plugins::parse_workspace_profile(
        R"({"name": "harbor", "situation": {"dir": "data/situation", "scenes": "data", "assets": "assets"}})",
        root / "harbor.studio.json", [](const std::string&) { return std::optional<std::string>(); }, err);
    ASSERT_TRUE(profile.has_value());
    EXPECT_EQ(profile->situation.dir.lexically_normal(), (root / "data" / "situation").lexically_normal());
    EXPECT_EQ(profile->situation.scenes.lexically_normal(), (root / "data").lexically_normal());
    EXPECT_EQ(profile->situation.assets.lexically_normal(), (root / "assets").lexically_normal());

    const auto bad = plugins::parse_workspace_profile(R"({"name": "harbor", "situation": {"dir": 3}})",
                                                      root / "harbor.studio.json",
                                                      [](const std::string&) { return std::optional<std::string>(); }, err);
    EXPECT_FALSE(bad.has_value());
    const auto absent = plugins::parse_workspace_profile(R"({"name": "harbor"})", root / "harbor.studio.json",
                                                         [](const std::string&) { return std::optional<std::string>(); }, err);
    ASSERT_TRUE(absent.has_value());
    EXPECT_TRUE(absent->situation.dir.empty());
}

// ---- reading ------------------------------------------------------------------------------------

TEST(StudioSituation, ReadRoutesDescribeTheSet) {
    const Project   project("read");
    SituationPlugin p(project.profiles(), studio_test::quiet());

    const JsonValue set = get_json(p, "/api/set");
    EXPECT_TRUE(set.find("configured")->as_bool());
    EXPECT_EQ(size_at(set, "layers"), 2u);
    EXPECT_EQ(size_at(set, "keys"), 3u);
    EXPECT_EQ(size_at(set, "facts"), 2u);
    ASSERT_EQ(size_at(set, "definitions"), 1u);
    const JsonValue& row = set.find("definitions")->a->front();
    EXPECT_EQ(text_at(row, "id"), "harbor-night");
    EXPECT_EQ(text_at(row, "layer"), "place");
    EXPECT_EQ(number_at(row, "priority"), 10.0);
    EXPECT_EQ(number_at(row, "errors"), 0.0);
    EXPECT_EQ(number_at(row, "needs_missing"), 1.0);   // the lock has no entry for its asset yet
    EXPECT_EQ(number_at(row, "stages"), 1.0);

    const JsonValue one = get_json(p, "/api/situation?id=harbor-night");
    EXPECT_EQ(text_at(*one.find("definition"), "title"), "Harbor at night");
    EXPECT_EQ(text_at(*one.find("definition"), "studio_note"), "kept as it is");
    ASSERT_EQ(size_at(one, "stages"), 1u);
    EXPECT_EQ(text_at(one.find("stages")->a->front(), "id"), "harbor-night/pier");
    ASSERT_EQ(size_at(one, "needs"), 1u);
    EXPECT_EQ(text_at(one.find("needs")->a->front(), "state"), "missing");
    EXPECT_EQ(call(p, get("/api/situation?id=nowhere")).status, 404);

    const JsonValue check = get_json(p, "/api/check");
    EXPECT_TRUE(check.find("usable")->as_bool());
    EXPECT_TRUE(check.find("findings")->is_array());

    const JsonValue stages = get_json(p, "/api/stages");
    ASSERT_EQ(size_at(stages, "stages"), 1u);
    EXPECT_EQ(text_at(*stages.find("stages")->a->front().find("recipe"), "situation"), "harbor-night");

    EXPECT_EQ(size_at(get_json(p, "/api/lock"), "entries"), 0u);
    EXPECT_EQ(call(p, get("/api/nothing")).status, 404);
}

TEST(StudioSituation, FilesListsOnlyTheProfileFolders) {
    const Project   project("files");
    SituationPlugin p(project.profiles(), studio_test::quiet());

    const JsonValue scenes = get_json(p, "/api/files?kind=scenes");
    ASSERT_EQ(size_at(scenes, "files"), 1u);   // only *.scene.json, not the situation files beside it
    EXPECT_EQ(scenes.find("files")->a->front().as_string(), "harbor.scene.json");

    const JsonValue assets = get_json(p, "/api/files?kind=assets&q=night");
    ASSERT_EQ(size_at(assets, "files"), 1u);
    EXPECT_EQ(assets.find("files")->a->front().as_string(), "audio/harbor_night_loop.bin");
    EXPECT_EQ(size_at(get_json(p, "/api/files?kind=assets&q=nothing-like-this"), "files"), 0u);

    // There is no way to name a folder: an unknown kind is refused, extra members are ignored.
    EXPECT_EQ(call(p, get("/api/files?kind=home")).status, 400);
    EXPECT_EQ(call(p, get("/api/files")).status, 400);
    const JsonValue ignored = get_json(p, "/api/files?kind=scenes&dir=..&root=/");
    EXPECT_EQ(size_at(ignored, "files"), 1u);
}

// ---- saving -------------------------------------------------------------------------------------

TEST(StudioSituation, CreateCheckSaveAndReadBack) {
    const Project   project("save");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    const fs::path  file = project.dir() / "situations" / "harbor-day.situation.json";

    const auto made = call(p, post("/api/situation",
        R"({"create": true, "definition": {"id": "harbor-day", "title": "Harbor by day", "layer": "place", "priority": 5,
            "channels": {"look": {"values": {"look.exposure": 0.4}}}, "author_note": "kept"}})"));
    ASSERT_EQ(made.status, 200);
    EXPECT_EQ(text_at(parse(made.body), "file"), "situations/harbor-day.situation.json");
    ASSERT_TRUE(fs::exists(file));
    const JsonValue on_disk = parse(read(file));
    EXPECT_EQ(text_at(on_disk, "schema"), "ergo-situation-v1");   // added when the body has none
    EXPECT_EQ(text_at(on_disk, "author_note"), "kept");            // unknown members stay

    // Creating the same id again does not overwrite.
    EXPECT_EQ(call(p, post("/api/situation", R"({"create": true, "definition": {"id": "harbor-day", "layer": "place"}})")).status, 409);
    EXPECT_EQ(text_at(parse(read(file)), "title"), "Harbor by day");

    // Saving without `create` overwrites.
    ASSERT_EQ(call(p, post("/api/situation",
        R"({"definition": {"id": "harbor-day", "title": "Harbor at noon", "layer": "place", "priority": 6}})")).status, 200);
    EXPECT_EQ(text_at(parse(read(file)), "title"), "Harbor at noon");
    EXPECT_EQ(size_at(get_json(p, "/api/set"), "definitions"), 2u);

    // The write went through a temporary file and left none behind.
    for (const auto& entry : fs::directory_iterator(project.dir() / "situations")) {
        EXPECT_EQ(entry.path().filename().string().find(".tmp"), std::string::npos);
    }

    ASSERT_EQ(call(p, post("/api/situation/delete", R"({"id": "harbor-day"})")).status, 200);
    EXPECT_FALSE(fs::exists(file));
    EXPECT_EQ(call(p, post("/api/situation/delete", R"({"id": "harbor-day"})")).status, 404);
}

TEST(StudioSituation, SetHashIsWhatAGameReadingTheFolderWouldSay) {
    const Project   project("hash");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    const auto from_files = [&project] {
        const ergo::situation::LoadResult loaded = ergo::situation::load_set_from_dir(project.dir().u8string());
        return ergo::situation::set_hash(*loaded.set, loaded.lock.get());
    };
    const std::string before = text_at(get_json(p, "/api/set"), "set_hash");
    EXPECT_EQ(before.size(), 16u);
    EXPECT_EQ(before, from_files());

    // A saved value changes what a game would run, so the hash moves: a game that still says the
    // old one has not read the definitions again.
    ASSERT_EQ(call(p, post("/api/situation",
        R"({"create": true, "definition": {"id": "harbor-day", "title": "Harbor by day", "layer": "place", "priority": 5,
            "channels": {"look": {"values": {"look.exposure": 0.4}}}}})")).status, 200);
    const std::string after = text_at(get_json(p, "/api/set"), "set_hash");
    EXPECT_NE(after, before);
    EXPECT_EQ(after, from_files());

    // A recipe is sent to the game when it is staged; saving one changes nothing a game loaded.
    ASSERT_EQ(call(p, post("/api/stage",
        R"({"recipe": {"id": "harbor-day/noon", "situation": "harbor-day", "scenes": [{"file": "harbor.scene.json"}]}})")).status, 200);
    EXPECT_EQ(text_at(get_json(p, "/api/set"), "set_hash"), after);
}

TEST(StudioSituation, SavedFilesWriteRoundNumbersAsPlainDigits) {
    const Project   project("digits");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    ASSERT_EQ(call(p, post("/api/situation",
        R"({"create": true, "definition": {"id": "harbor-day", "title": "Harbor by day", "layer": "place", "priority": 50,
            "channels": {"look": {"values": {"look.exposure": 0.4}}}}})")).status, 200);
    const std::string definition = read(project.dir() / "situations" / "harbor-day.situation.json");
    EXPECT_NE(definition.find("\"priority\": 50"), std::string::npos);
    EXPECT_EQ(definition.find("e+"), std::string::npos);   // it was "5e+01"

    ASSERT_EQ(call(p, post("/api/stage",
        R"({"recipe": {"id": "harbor-day/noon", "situation": "harbor-day", "scenes": [{"file": "harbor.scene.json"}],
            "camera": {"scene": "harbor", "pos": [0, 1.6, -4], "target": [0, 1.2, 0], "fov_deg": 50}}})")).status, 200);
    const std::string recipe = read(project.dir() / "stages" / "harbor-day__noon.stage.json");
    EXPECT_NE(recipe.find("\"fov_deg\": 50"), std::string::npos);
    EXPECT_NE(recipe.find("1.6"), std::string::npos);
    EXPECT_EQ(recipe.find("e+"), std::string::npos);
}

TEST(StudioSituation, SaveWithErrorsIsRefusedAndWritesNothing) {
    const Project   project("refuse");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    const fs::path  file   = project.dir() / "situations" / "harbor-night.situation.json";
    const std::string before = read(file);

    // A layer the set does not have.
    auto refused = call(p, post("/api/situation", R"({"definition": {"id": "harbor-night", "layer": "nowhere", "priority": 1}})"));
    EXPECT_EQ(refused.status, 422);
    JsonValue body = parse(refused.body);
    EXPECT_FALSE(body.find("ok")->as_bool());
    ASSERT_TRUE(size_at(body, "findings") > 0u);
    EXPECT_EQ(text_at(body.find("findings")->a->front(), "severity"), "error");
    EXPECT_EQ(read(file), before);

    // A value outside the key's range, a key the set does not have.
    EXPECT_EQ(call(p, post("/api/situation", R"({"definition": {"id": "harbor-night", "layer": "place",
        "channels": {"look": {"values": {"look.exposure": 99}}}}})")).status, 422);
    EXPECT_EQ(call(p, post("/api/situation", R"({"definition": {"id": "harbor-night", "layer": "place",
        "channels": {"look": {"values": {"look.unknown": 1}}}}})")).status, 422);
    EXPECT_EQ(read(file), before);

    // A new definition with an error makes no file.
    EXPECT_EQ(call(p, post("/api/situation", R"({"create": true, "definition": {"id": "fog", "layer": "nowhere"}})")).status, 422);
    EXPECT_FALSE(fs::exists(project.dir() / "situations" / "fog.situation.json"));

    // Not a definition at all.
    EXPECT_EQ(call(p, post("/api/situation", R"({"definition": "text"})")).status, 400);
    EXPECT_EQ(call(p, post("/api/situation", R"({})")).status, 400);
    EXPECT_EQ(call(p, post("/api/situation", "not json")).status, 400);
}

TEST(StudioSituation, ErrorsElsewhereDoNotBlockARepair) {
    const Project project("repair");
    // Another definition is already wrong on disk.
    write(project.dir() / "situations" / "storm.situation.json",
          R"({"schema": "ergo-situation-v1", "id": "storm", "layer": "nowhere", "priority": 1})");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    EXPECT_FALSE(get_json(p, "/api/check").find("usable")->as_bool());

    // A correct save of a different definition still goes through...
    EXPECT_EQ(call(p, post("/api/situation",
        R"({"definition": {"id": "harbor-night", "title": "Night", "layer": "place", "priority": 3}})")).status, 200);
    // ...and so does the repair of the wrong one.
    EXPECT_EQ(call(p, post("/api/situation", R"({"definition": {"id": "storm", "layer": "weather", "priority": 1}})")).status, 200);
    EXPECT_TRUE(get_json(p, "/api/check").find("usable")->as_bool());
}
