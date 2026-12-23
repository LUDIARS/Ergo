// The "situation" plugin: paths and links that leave the profile's folders are refused, recipes,
// the asset lock and the export stay inside them, and writes need the local gate and the guard.
#include "situation_test_support.h"

#include <gtest/gtest.h>

#include <chrono>

using namespace ergo::studio;
using namespace situation_test;

TEST(StudioSituation, PathsOutsideTheFoldersAreRefused) {
    const Project   project("outside");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    const fs::path  outside = project.root / "data" / "escaped.situation.json";

    // An id is the file name: one that could leave the folder is not an id.
    for (const char* id : {"../escaped", "..", "a/b", "C:evil", "/abs", "a\\b", ""}) {
        const std::string body = std::string(R"({"definition": {"id": ")") + (std::string(id) == "a\\b" ? "a\\\\b" : id) +
                                 R"(", "layer": "place"}})";
        EXPECT_EQ(call(p, post("/api/situation", body)).status, 422);
        const std::string del = std::string(R"({"id": ")") + (std::string(id) == "a\\b" ? "a\\\\b" : id) + R"("})";
        EXPECT_EQ(call(p, post("/api/situation/delete", del)).status, 400);
    }
    EXPECT_FALSE(fs::exists(outside));

    // Recipes: the id may have one '/', nothing more.
    EXPECT_EQ(call(p, post("/api/stage", R"({"recipe": {"id": "../../escaped", "situation": "harbor-night"}})")).status, 422);
    EXPECT_EQ(call(p, post("/api/stage/delete", R"({"id": "../../escaped"})")).status, 400);
    EXPECT_EQ(call(p, post("/api/stage", R"({"recipe": {"id": "harbor-night/pier", "situation": "harbor-night",
        "scenes": [{"file": "../outside.scene.json"}]}})")).status, 422);

    // The asset lock: only files under the asset root that exist.
    EXPECT_EQ(call(p, post("/api/lock/assign", R"({"asset": "asset:harbor-night/ambience", "file": "../data/harbor.scene.json"})")).status, 400);
    EXPECT_EQ(call(p, post("/api/lock/assign", R"({"asset": "asset:harbor-night/ambience", "file": "/etc/hosts"})")).status, 400);
    EXPECT_EQ(call(p, post("/api/lock/assign", R"({"asset": "asset:harbor-night/ambience", "file": "audio/missing.bin"})")).status, 404);
    EXPECT_EQ(size_at(get_json(p, "/api/lock"), "entries"), 0u);

    // A body cannot bring its own folder.
    ASSERT_EQ(call(p, post("/api/situation", R"({"dir": "/tmp", "root": "/", "definition":
        {"id": "harbor-dusk", "layer": "place", "priority": 2}})")).status, 200);
    EXPECT_TRUE(fs::exists(project.dir() / "situations" / "harbor-dusk.situation.json"));
}

TEST(StudioSituation, LinksOutOfTheFolderAreRefused) {
    const Project  project("links");
    const fs::path elsewhere = fresh_dir("links-target");
    std::error_code ec;
    fs::remove_all(project.dir() / "stages", ec);
    fs::create_directory_symlink(elsewhere, project.dir() / "stages", ec);
    if (ec) return;   // this account cannot make links (Windows without the privilege): nothing to check

    SituationPlugin p(project.profiles(), studio_test::quiet());
    const auto saved = call(p, post("/api/stage", R"({"recipe": {"id": "harbor-night/pier", "situation": "harbor-night"}})"));
    EXPECT_EQ(saved.status, 400);
    EXPECT_TRUE(fs::is_empty(elsewhere));
}

TEST(StudioSituation, StagesLockAndExport) {
    const Project   project("stages");
    SituationPlugin p(project.profiles(), studio_test::quiet());

    // A recipe of a situation that does not exist is refused by the check.
    EXPECT_EQ(call(p, post("/api/stage", R"({"recipe": {"id": "nowhere/x", "situation": "nowhere"}})")).status, 422);

    ASSERT_EQ(call(p, post("/api/stage", R"({"recipe": {"id": "harbor-night/quay", "situation": "harbor-night",
        "title": "On the quay", "scenes": [{"file": "harbor.scene.json"}]}})")).status, 200);
    EXPECT_TRUE(fs::exists(project.dir() / "stages" / "harbor-night__quay.stage.json"));
    EXPECT_EQ(size_at(get_json(p, "/api/stages"), "stages"), 2u);

    // A definition recipes point at cannot be deleted.
    const auto kept = call(p, post("/api/situation/delete", R"({"id": "harbor-night"})"));
    EXPECT_EQ(kept.status, 409);
    EXPECT_NE(text_at(parse(kept.body), "err").find("harbor-night/pier"), std::string::npos);
    EXPECT_TRUE(fs::exists(project.dir() / "situations" / "harbor-night.situation.json"));

    ASSERT_EQ(call(p, post("/api/stage/delete", R"({"id": "harbor-night/quay"})")).status, 200);
    EXPECT_FALSE(fs::exists(project.dir() / "stages" / "harbor-night__quay.stage.json"));

    // Assigning by hand resolves the need.
    EXPECT_EQ(call(p, post("/api/lock/assign", R"({"asset": "asset:harbor-night/ambience"})")).status, 400);
    ASSERT_EQ(call(p, post("/api/lock/assign", R"({"asset": "asset:harbor-night/ambience", "kind": "sound.ambience",
        "file": "audio/harbor_night_loop.bin"})")).status, 200);
    const JsonValue lock = get_json(p, "/api/lock");
    ASSERT_EQ(size_at(lock, "entries"), 1u);
    const JsonValue& entry = lock.find("entries")->a->front();
    EXPECT_EQ(text_at(entry, "state"), "resolved");
    EXPECT_EQ(text_at(entry, "by"), "human");
    EXPECT_EQ(text_at(entry, "file"), "audio/harbor_night_loop.bin");
    EXPECT_EQ(number_at(get_json(p, "/api/set").find("definitions")->a->front(), "needs_missing"), 0.0);
    // By name instead of by file replaces the entry, it does not add one.
    ASSERT_EQ(call(p, post("/api/lock/assign", R"({"asset": "asset:harbor-night/ambience", "name": "amb_harbor_night"})")).status, 200);
    EXPECT_EQ(size_at(get_json(p, "/api/lock"), "entries"), 1u);

    const auto exported = call(p, post("/api/export", "{}"));
    ASSERT_EQ(exported.status, 200);
    EXPECT_EQ(text_at(parse(exported.body), "file"), "out/situation.pack.json");
    const std::string pack = read(project.dir() / "out" / "situation.pack.json");
    EXPECT_EQ(text_at(parse(pack), "schema"), "ergo-situation-pack-v1");
    // The pack carries the values the definitions set: without them every key ships at its default.
    // (The key list names the key as a string value; only a definition's values name it as a member.)
    EXPECT_NE(pack.find("\"look.exposure\":"), std::string::npos);

    // A set with an error is not exported.
    write(project.dir() / "situations" / "storm.situation.json",
          R"({"schema": "ergo-situation-v1", "id": "storm", "layer": "nowhere", "priority": 1})");
    fs::remove(project.dir() / "out" / "situation.pack.json");
    EXPECT_EQ(call(p, post("/api/export", "{}")).status, 422);
    EXPECT_FALSE(fs::exists(project.dir() / "out" / "situation.pack.json"));
}

TEST(StudioSituation, WritesNeedTheLocalGateAndTheGuard) {
    const Project   project("guard");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    const std::string body = R"({"definition": {"id": "harbor-dusk", "layer": "place", "priority": 2}})";
    const fs::path    file = project.dir() / "situations" / "harbor-dusk.situation.json";

    net::HttpRequest remote = post("/api/situation", body);
    remote.gate = net::Gate::remote;
    EXPECT_EQ(call(p, remote).status, 403);

    net::HttpRequest other_host = post("/api/situation", body);
    other_host.headers["host"] = "example.invalid";
    EXPECT_EQ(call(p, other_host).status, 403);

    net::HttpRequest other_origin = post("/api/situation", body);
    other_origin.headers["origin"] = "http://example.invalid";
    EXPECT_EQ(call(p, other_origin).status, 403);

    net::HttpRequest form = post("/api/situation", body);
    form.headers["content-type"] = "text/plain";
    EXPECT_EQ(call(p, form).status, 403);

    net::HttpRequest put = post("/api/situation", body);
    put.method = "PUT";
    EXPECT_EQ(call(p, put).status, 405);

    net::HttpRequest live = post("/api/live/reload", "{}");
    live.gate = net::Gate::remote;
    EXPECT_EQ(call(p, live).status, 403);

    EXPECT_FALSE(fs::exists(file));
    EXPECT_EQ(call(p, post("/api/situation", body)).status, 200);
    EXPECT_TRUE(fs::exists(file));
    // Reading is allowed on the remote gate.
    net::HttpRequest read_remote = get("/api/set");
    read_remote.gate = net::Gate::remote;
    EXPECT_EQ(call(p, read_remote).status, 200);
}
