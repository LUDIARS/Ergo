// The "situation" plugin (spec/feature/tool/situation.md): the routes over the profile's three
// folders, refusing paths that leave them, refusing a save the check finds wrong, the relay to
// the game with its time limit, a profile without the setting, and what the tab works out from
// the answers (why an operation cannot be done, the definition a form describes, tried values).
// The names in the fixtures (a harbor, a pier) are made up.
#include "../../tools/studio/plugins/situation/situation_plugin.h"
#include "../../tools/studio/views/situation_view_model.h"

#include "fake_ws.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>

using namespace ergo::studio;
namespace fs    = std::filesystem;
namespace jsonm = ergo::common::jsonm;
namespace model = ergo::studio::views::situation_model;
using plugins::situation::SituationPlugin;
using studio_test::JsonValue;

namespace {

fs::path fresh_dir(const std::string& tag) {
    static std::atomic<int> n{0};
    const fs::path dir = fs::temp_directory_path() / ("ergo-situation-" + tag + "-" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

std::string read(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

JsonValue parse(const std::string& text) {
    JsonValue v;
    jsonm::parse(text, v);
    return v;
}

std::string text_at(const JsonValue& v, const char* key) {
    const JsonValue* f = v.find(key);
    return f != nullptr ? f->as_string() : std::string();
}

double number_at(const JsonValue& v, const char* key) {
    const JsonValue* f = v.find(key);
    return f != nullptr ? f->as_number() : -1.0;
}

std::size_t size_at(const JsonValue& v, const char* key) {
    const JsonValue* f = v.find(key);
    return f != nullptr && f->is_array() ? f->a->size() : 0;
}

const char* const kNight = R"({
  "schema": "ergo-situation-v1", "id": "harbor-night", "title": "Harbor at night", "layer": "place", "priority": 10,
  "describe": {"summary": "Night at the harbor", "tags": ["harbor", "night"]},
  "when": {"all": [{"fact": "area.name", "op": "eq", "value": "harbor"}, {"fact": "clock.hour", "op": "ge", "value": 19}]},
  "needs": [{"id": "amb", "asset": "asset:harbor-night/ambience", "kind": "sound.ambience"}],
  "channels": {"look": {"values": {"look.exposure": -0.6}}},
  "studio_note": "kept as it is"
})";

const char* const kPier = R"({
  "schema": "ergo-situation-stage-v1", "id": "harbor-night/pier", "situation": "harbor-night", "title": "On the pier",
  "scenes": [{"file": "harbor.scene.json"}], "facts": {"area.name": "harbor", "clock.hour": 23}
})";

/// A project folder with a small situation set, one scene file and one asset file.
struct Project {
    fs::path root;

    explicit Project(const std::string& tag) : root(fresh_dir(tag)) {
        const fs::path dir = root / "data" / "situation";
        write(dir / "set.json", R"({"schema": "ergo-situation-set-v1", "unit": "tick",
            "layers": [{"id": "place", "title": "Place"}, {"id": "weather", "title": "Weather"}]})");
        write(dir / "keys.json", R"({"schema": "ergo-situation-keys-v1", "keys": [
            {"key": "look.exposure", "channel": "look", "type": "number", "min": -4, "max": 4, "default": 0, "blend": "linear"},
            {"key": "fx.rain", "channel": "look", "type": "bool", "default": false},
            {"key": "sound.music.state", "channel": "sound", "type": "string", "default": ""}]})");
        write(dir / "facts.json", R"({"schema": "ergo-situation-facts-v1", "facts": [
            {"fact": "area.name", "type": "string", "source": "host"},
            {"fact": "clock.hour", "type": "number", "source": "host"}]})");
        write(dir / "assets.lock.json", R"({"schema": "ergo-situation-assets-lock-v1", "entries": []})");
        write(dir / "situations" / "harbor-night.situation.json", kNight);
        write(dir / "stages" / "harbor-night__pier.stage.json", kPier);
        write(root / "data" / "harbor.scene.json", "{}");
        write(root / "assets" / "audio" / "harbor_night_loop.bin", "loop");
    }

    fs::path dir() const { return root / "data" / "situation"; }

    std::shared_ptr<plugins::FixedProfiles> profiles(bool with_situation = true) const {
        plugins::ProfileSet     set;
        plugins::WorkspaceProfile p;
        p.name = "harbor";
        p.root = root;
        if (with_situation) {
            p.situation.dir    = dir();
            p.situation.scenes = root / "data";
            p.situation.assets = root / "assets";
        }
        set.profiles.push_back(p);
        return std::make_shared<plugins::FixedProfiles>(set);
    }
};

net::HttpRequest get(const std::string& path_and_query) {
    net::HttpRequest r;
    r.method = "GET";
    const auto q = path_and_query.find('?');
    r.path = "/situation" + path_and_query.substr(0, q);
    std::size_t start = q == std::string::npos ? path_and_query.size() : q + 1;
    while (start < path_and_query.size()) {
        const auto        end  = path_and_query.find('&', start);
        const std::string pair = path_and_query.substr(start, end == std::string::npos ? std::string::npos : end - start);
        const auto        eq   = pair.find('=');
        r.query[pair.substr(0, eq)] = eq == std::string::npos ? "" : pair.substr(eq + 1);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return r;
}

/// A POST the mutation guard lets through: a loopback Host and a JSON body.
net::HttpRequest post(const std::string& path, const std::string& body) {
    net::HttpRequest r;
    r.method = "POST";
    r.path   = "/situation" + path;
    r.body   = body;
    r.headers["host"]         = "localhost:5170";
    r.headers["content-type"] = "application/json";
    return r;
}

net::HttpResponse call(SituationPlugin& p, const net::HttpRequest& r) {
    return p.handle(r, r.path.substr(std::string("/situation").size()));
}

JsonValue get_json(SituationPlugin& p, const std::string& path_and_query) { return parse(call(p, get(path_and_query)).body); }

/// A game on /situation/ws that answers what the plugin sends, inside send_text().
class GameConn final : public net::IWsConnection {
public:
    explicit GameConn(uint64_t id) : id_(id) {}
    uint64_t id() const override { return id_; }
    void     close(uint16_t) override { open_ = false; }
    bool     is_open() const override { return open_; }
    void     send_text(const std::string& text) override {
        sent.push_back(parse(text));
        if (answer) answer(sent.back());
    }

    std::vector<JsonValue>                sent;     ///< the frames the plugin sent, oldest first
    std::function<void(const JsonValue&)> answer;   ///< what the game does with one of them

private:
    uint64_t id_;
    bool     open_ = true;
};

struct Game {
    std::shared_ptr<GameConn> conn;
    net::WsHandlers           h;

    /// Send one frame to the plugin as the game.
    void say(const std::string& json) const { h.on_text(json); }
};

Game connect(SituationPlugin& p, uint64_t id, const std::string& app, const std::string& caps) {
    Game g;
    g.conn = std::make_shared<GameConn>(id);
    g.h    = p.on_open(net::HttpRequest{}, g.conn);
    g.say(R"({"type": "hello", "app": ")" + app + R"(", "proto": 1, "caps": )" + caps + R"(, "set_hash": "00ff"})");
    return g;
}

/// Make the game acknowledge every request with `ok`.
void ack_all(Game& g, bool ok, const std::string& error = {}) {
    const net::WsHandlers h = g.h;
    g.conn->answer = [h, ok, error](const JsonValue& frame) {
        JsonValue ack = JsonValue::make_object();
        ack.set("type", JsonValue::make_string("ack"));
        ack.set("seq", *frame.find("seq"));
        ack.set("ok", JsonValue::make_bool(ok));
        ack.set("error", JsonValue::make_string(error));
        h.on_text(jsonm::serialize(ack));
    };
}

const char* const kAllCaps = R"(["pin", "preview", "stage", "capture", "goto", "reload"])";

} // namespace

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

// ---- the running game ---------------------------------------------------------------------------

TEST(StudioSituation, LiveShowsGamesStateAndReports) {
    const Project   project("live");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    EXPECT_EQ(size_at(get_json(p, "/api/live"), "games"), 0u);
    const uint64_t at_start = p.live_revision();

    Game game = connect(p, 7, "harbor-demo", kAllCaps);
    EXPECT_GT(p.live_revision(), at_start);
    game.say(R"({"type": "state", "layers": [{"layer": "place", "active": "harbor-night", "candidate": "", "pinned": ""}],
        "facts": [{"fact": "area.name", "value": "harbor", "override": false}], "values": {"look.exposure": -0.6}})");
    for (int i = 0; i < 25; ++i) {
        game.say(R"({"type": "stage_report", "phase": "done", "report": {"recipe": "harbor-night/pier", "steps": )" +
                 std::to_string(i) + R"(, "files_read": 0}})");
    }
    game.say("not json");
    game.say(R"({"type": "something-else"})");

    const JsonValue live = get_json(p, "/api/live");
    ASSERT_EQ(size_at(live, "games"), 1u);
    const JsonValue& shown = live.find("games")->a->front();
    EXPECT_EQ(text_at(shown, "app"), "harbor-demo");
    EXPECT_EQ(text_at(shown, "set_hash"), "00ff");
    EXPECT_EQ(size_at(shown, "caps"), 6u);
    EXPECT_EQ(text_at(shown.find("state")->find("layers")->a->front(), "active"), "harbor-night");
    ASSERT_EQ(size_at(shown, "reports"), 20u);   // the last 20 of 25
    EXPECT_EQ(number_at(*shown.find("reports")->a->back().find("report"), "steps"), 24.0);
    EXPECT_EQ(text_at(*live.find("requires"), "fact"), "pin");
    EXPECT_EQ(number_at(parse(call(p, get("/api/health")).body), "games"), 1.0);

    // A connection that never said hello is not a game.
    Game silent;
    silent.conn = std::make_shared<GameConn>(8);
    silent.h    = p.on_open(net::HttpRequest{}, silent.conn);
    silent.say(R"({"type": "state", "layers": []})");
    EXPECT_EQ(size_at(get_json(p, "/api/live"), "games"), 1u);

    game.h.on_close();
    EXPECT_EQ(size_at(get_json(p, "/api/live"), "games"), 0u);
}

TEST(StudioSituation, RelayWaitsForTheAckAndWritesNoFile) {
    const Project   project("relay");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    Game            game = connect(p, 1, "harbor-demo", kAllCaps);
    ack_all(game, true);
    const std::string definition_before = read(project.dir() / "situations" / "harbor-night.situation.json");

    auto done = call(p, post("/api/live/pin", R"({"layer": "place", "id": "harbor-night"})"));
    ASSERT_EQ(done.status, 200);
    EXPECT_EQ(text_at(parse(done.body), "app"), "harbor-demo");
    ASSERT_EQ(game.conn->sent.size(), 1u);
    EXPECT_EQ(text_at(game.conn->sent[0], "type"), "pin");
    EXPECT_EQ(text_at(game.conn->sent[0], "layer"), "place");
    EXPECT_EQ(text_at(game.conn->sent[0], "id"), "harbor-night");
    EXPECT_GT(number_at(game.conn->sent[0], "seq"), 0.0);

    // A try goes to the game and nowhere else.
    ASSERT_EQ(call(p, post("/api/live/preview", R"({"app": "harbor-demo", "values": {"look.exposure": 1.5}})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[1], "type"), "preview");
    EXPECT_EQ(number_at(*game.conn->sent[1].find("values"), "look.exposure"), 1.5);
    EXPECT_EQ(read(project.dir() / "situations" / "harbor-night.situation.json"), definition_before);

    ASSERT_EQ(call(p, post("/api/live/fact", R"({"facts": {"clock.hour": 23}})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[2], "type"), "fact_override");
    ASSERT_EQ(call(p, post("/api/live/fact", R"({"clear": ["clock.hour"]})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[3], "type"), "fact_clear");
    EXPECT_EQ(size_at(game.conn->sent[3], "facts"), 1u);

    // stage: the Studio reads the saved recipe and sends its content.
    ASSERT_EQ(call(p, post("/api/live/stage", R"({"id": "harbor-night/pier"})")).status, 200);
    EXPECT_EQ(text_at(game.conn->sent[4], "type"), "stage");
    EXPECT_EQ(text_at(*game.conn->sent[4].find("recipe"), "title"), "On the pier");
    EXPECT_EQ(call(p, post("/api/live/stage", R"({"id": "harbor-night/nothing"})")).status, 400);
    EXPECT_EQ(call(p, post("/api/live/stage", R"({"id": "../../escaped"})")).status, 400);
    EXPECT_EQ(game.conn->sent.size(), 5u);   // nothing was sent for the two refusals

    for (const char* op : {"unpin", "preview_clear", "stage_clear", "reload"}) {
        EXPECT_EQ(call(p, post(std::string("/api/live/") + op, "{}")).status, 200);
    }
    EXPECT_EQ(text_at(game.conn->sent.back(), "type"), "reload");
    EXPECT_EQ(call(p, post("/api/live/dance", "{}")).status, 404);
}

TEST(StudioSituation, CaptureReturnsTheRecipeWithoutSavingIt) {
    const Project   project("capture");
    SituationPlugin p(project.profiles(), studio_test::quiet());
    Game            game = connect(p, 1, "harbor-demo", kAllCaps);
    const net::WsHandlers h = game.h;
    game.conn->answer = [h](const JsonValue& frame) {
        const std::string seq = jsonm::serialize(*frame.find("seq"));
        h.on_text(R"({"type": "ack", "seq": )" + seq + R"(, "ok": true, "error": ""})");
        h.on_text(R"({"type": "stage_captured", "seq": )" + seq +
                  R"(, "recipe": {"schema": "ergo-situation-stage-v1", "id": "harbor-night/now", "situation": "harbor-night"}})");
    };

    const auto captured = call(p, post("/api/live/capture", R"({"id": "harbor-night/now", "situation": "harbor-night"})"));
    ASSERT_EQ(captured.status, 200);
    EXPECT_EQ(text_at(game.conn->sent[0], "type"), "capture_stage");
    EXPECT_EQ(text_at(*parse(captured.body).find("recipe"), "id"), "harbor-night/now");
    // Nothing is a file until the user saves it.
    EXPECT_FALSE(fs::exists(project.dir() / "stages" / "harbor-night__now.stage.json"));
    EXPECT_EQ(size_at(get_json(p, "/api/stages"), "stages"), 1u);
}

TEST(StudioSituation, RelayTimesOutRefusesAndNoticesADisconnect) {
    const Project   project("timeout");
    SituationPlugin p(project.profiles(), studio_test::quiet(), std::chrono::milliseconds(40));
    Game            game = connect(p, 1, "harbor-demo", kAllCaps);

    // The game never answers.
    const auto started = std::chrono::steady_clock::now();
    const auto late    = call(p, post("/api/live/pin", R"({"layer": "place", "id": "harbor-night"})"));
    EXPECT_EQ(late.status, 504);
    EXPECT_EQ(text_at(parse(late.body), "reason"), "timeout");
    EXPECT_LT(std::chrono::steady_clock::now() - started, std::chrono::seconds(2));

    // An ack for another request does not answer this one.
    const net::WsHandlers h = game.h;
    game.conn->answer = [h](const JsonValue&) { h.on_text(R"({"type": "ack", "seq": 999999, "ok": true})"); };
    EXPECT_EQ(call(p, post("/api/live/reload", "{}")).status, 504);

    // The game says no.
    ack_all(game, false, "unknown situation");
    const auto no = call(p, post("/api/live/pin", R"({"layer": "place", "id": "nowhere"})"));
    EXPECT_EQ(no.status, 409);
    EXPECT_EQ(text_at(parse(no.body), "reason"), "refused");
    EXPECT_EQ(text_at(parse(no.body), "err"), "unknown situation");

    // The game leaves while the request waits.
    game.conn->answer = [h](const JsonValue&) { h.on_close(); };
    const auto gone = call(p, post("/api/live/reload", "{}"));
    EXPECT_EQ(gone.status, 409);
    EXPECT_EQ(text_at(parse(gone.body), "reason"), "refused");
    EXPECT_EQ(SituationPlugin::kAckTimeout, std::chrono::milliseconds(2000));
}

TEST(StudioSituation, NotConnectedAndUnsupportedCarryAReason) {
    const Project   project("reason");
    SituationPlugin p(project.profiles(), studio_test::quiet(), std::chrono::milliseconds(40));

    // No game.
    for (const char* op : {"pin", "unpin", "preview", "preview_clear", "fact", "stage", "stage_clear", "capture", "reload"}) {
        const auto r = call(p, post(std::string("/api/live/") + op, R"({"id": "harbor-night/pier"})"));
        EXPECT_EQ(r.status, 409);
        EXPECT_EQ(text_at(parse(r.body), "reason"), "not_connected");
        EXPECT_FALSE(text_at(parse(r.body), "err").empty());
    }

    // A game that only watches: it said hello with no capability.
    Game watcher = connect(p, 1, "harbor-view", "[]");
    ack_all(watcher, true);
    for (const char* op : {"pin", "preview", "fact", "stage", "capture", "reload"}) {
        const auto r = call(p, post(std::string("/api/live/") + op, R"({"id": "harbor-night/pier"})"));
        EXPECT_EQ(r.status, 409);
        EXPECT_EQ(text_at(parse(r.body), "reason"), "unsupported");
    }
    EXPECT_TRUE(watcher.conn->sent.empty());   // nothing reached the game

    // Two games: the request has to say which.
    Game second = connect(p, 2, "harbor-demo", kAllCaps);
    ack_all(second, true);
    EXPECT_EQ(text_at(parse(call(p, post("/api/live/reload", "{}")).body), "reason"), "not_connected");
    EXPECT_EQ(call(p, post("/api/live/reload", R"({"app": "harbor-demo"})")).status, 200);
    EXPECT_EQ(text_at(parse(call(p, post("/api/live/reload", R"({"app": "harbor-view"})")).body), "reason"), "unsupported");
    EXPECT_EQ(text_at(parse(call(p, post("/api/live/reload", R"({"app": "nobody"})")).body), "reason"), "not_connected");

    // The tab reads the same answer: a line with the reason instead of a button.
    const JsonValue live = get_json(p, "/api/live");
    EXPECT_EQ(model::blocked_reason(live, "harbor-demo", "stage"), "");
    EXPECT_NE(model::blocked_reason(live, "harbor-view", "stage").find("対応していません"), std::string::npos);
    EXPECT_NE(model::blocked_reason(live, "nobody", "stage").find("つながっていません"), std::string::npos);
    second.h.on_close();
    watcher.h.on_close();
    EXPECT_NE(model::blocked_reason(get_json(p, "/api/live"), "", "preview").find("つながっていません"), std::string::npos);
}

// ---- what the tab works out --------------------------------------------------------------------

TEST(StudioSituationModel, FormFieldsMakeTheDefinitionAndKeepTheRest) {
    const JsonValue base = parse(kNight);
    const JsonValue keys = parse(R"([{"key": "look.exposure", "channel": "look", "type": "number"},
        {"key": "fx.rain", "channel": "look", "type": "bool"}, {"key": "sound.music.state", "channel": "sound", "type": "string"}])");

    model::DefinitionFields fields = model::fields_of(base);
    EXPECT_EQ(fields.title, "Harbor at night");
    EXPECT_EQ(fields.priority, "10");
    EXPECT_EQ(fields.tags, "harbor, night");
    EXPECT_EQ(fields.values["look.exposure"], "-0.6");

    fields.title                        = "Harbor after dark";
    fields.priority                     = "12";
    fields.tags                         = "harbor,  late ,";
    fields.values["look.exposure"]      = "";       // no longer written
    fields.values["fx.rain"]            = "true";
    fields.values["sound.music.state"]  = "calm";
    std::string err;
    const auto  edited = model::edited_definition(base, keys, fields, err);
    ASSERT_TRUE(edited.has_value());
    EXPECT_EQ(text_at(*edited, "title"), "Harbor after dark");
    EXPECT_EQ(number_at(*edited, "priority"), 12.0);
    EXPECT_EQ(size_at(*edited->find("describe"), "tags"), 2u);
    const JsonValue* look = edited->find("channels")->find("look")->find("values");
    EXPECT_TRUE(look->find("look.exposure") == nullptr);
    EXPECT_TRUE(look->find("fx.rain")->as_bool());
    EXPECT_EQ(text_at(*edited->find("channels")->find("sound")->find("values"), "sound.music.state"), "calm");
    EXPECT_EQ(text_at(*edited, "studio_note"), "kept as it is");   // members the form does not edit stay
    EXPECT_EQ(size_at(*edited, "needs"), 1u);
    EXPECT_TRUE(base.find("channels")->find("look")->find("values")->find("look.exposure") != nullptr);   // base untouched

    fields.values["fx.rain"] = "maybe";
    EXPECT_FALSE(model::edited_definition(base, keys, fields, err).has_value());
    EXPECT_NE(err.find("fx.rain"), std::string::npos);
    fields.values["fx.rain"] = "true";
    fields.priority = "high";
    EXPECT_FALSE(model::edited_definition(base, keys, fields, err).has_value());
    fields.priority = "1";
    fields.when = "{not json";
    EXPECT_FALSE(model::edited_definition(base, keys, fields, err).has_value());
    fields.when = "";
    const auto unconditional = model::edited_definition(base, keys, fields, err);
    ASSERT_TRUE(unconditional.has_value());
    EXPECT_TRUE(unconditional->find("when") == nullptr);
}

TEST(StudioSituationModel, OnlyChosenTriedValuesAreWritten) {
    const JsonValue base = parse(kNight);
    const JsonValue keys = parse(R"([{"key": "look.exposure", "channel": "look", "type": "number"},
        {"key": "fx.rain", "channel": "look", "type": "bool"}])");
    const std::map<std::string, std::string> tried{{"look.exposure", "-0.6"}, {"fx.rain", "true"}};

    const auto differences = model::tried_differences(base, tried);
    ASSERT_EQ(differences.size(), 1u);   // the exposure equals what is saved
    EXPECT_EQ(differences[0].key, "fx.rain");
    EXPECT_EQ(differences[0].saved, "");
    EXPECT_EQ(differences[0].tried, "true");

    std::string err;
    const auto  none = model::with_tried_values(base, keys, {{"look.exposure", "1.25"}, {"fx.rain", "true"}}, {}, err);
    ASSERT_TRUE(none.has_value());
    EXPECT_EQ(number_at(*none->find("channels")->find("look")->find("values"), "look.exposure"), -0.6);

    const auto one = model::with_tried_values(base, keys, {{"look.exposure", "1.25"}, {"fx.rain", "true"}}, {"look.exposure"}, err);
    ASSERT_TRUE(one.has_value());
    const JsonValue* values = one->find("channels")->find("look")->find("values");
    EXPECT_EQ(number_at(*values, "look.exposure"), 1.25);
    EXPECT_TRUE(values->find("fx.rain") == nullptr);   // tried but not chosen

    EXPECT_FALSE(model::with_tried_values(base, keys, {{"look.exposure", "bright"}}, {"look.exposure"}, err).has_value());
}

TEST(StudioSituationModel, ConditionAndReportText) {
    const auto lines = model::condition_lines(parse(kNight).find("when") != nullptr ? *parse(kNight).find("when") : JsonValue());
    ASSERT_EQ(lines.size(), 3u);
    EXPECT_EQ(lines[0].rfind("all", 0), 0u);
    EXPECT_EQ(lines[1], "  area.name eq harbor");
    EXPECT_EQ(lines[2], "  clock.hour ge 19");

    const std::string line = model::report_line(parse(
        R"({"type": "stage_report", "phase": "done", "report": {"recipe": "harbor-night/pier", "steps": 4, "skipped": 4,
            "files_read": 0, "prepare_ms": 1.5, "apply_ms": 0.25, "failures": []}})"));
    EXPECT_NE(line.find("harbor-night/pier"), std::string::npos);
    EXPECT_NE(line.find("4"), std::string::npos);
    EXPECT_NE(line.find("1.5"), std::string::npos);

    EXPECT_EQ(model::value_text(JsonValue::make_number(0.5)), "0.5");
    EXPECT_EQ(model::value_text(JsonValue::make_bool(true)), "true");
    EXPECT_TRUE(model::typed_value("number", "1e2").has_value());
    EXPECT_FALSE(model::typed_value("number", "1x").has_value());
    EXPECT_FALSE(model::typed_value("bool", "yes").has_value());
}
