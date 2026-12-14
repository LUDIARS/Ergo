// Domains and the plugin set of the open project (spec/feature/tool/domains.md): domain files,
// the plan worked out from a domain and a profile, the host's selection, the launcher's API,
// and the intake built on the domains' checks (spec/feature/tool/intake.md).
#include "ergo/studio/host/plugin_host.h"
#include "ergo/studio/host/plugin_loader.h"
#include "ergo/studio/project/domain.h"
#include "ergo/studio/project/intake.h"
#include "ergo/studio/project/launcher.h"
#include "ergo/studio/project/launcher_routes.h"
#include "ergo/studio/project/project_plugins.h"

#include "ergo/common/json_min.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <iostream>

using namespace ergo::studio;
using namespace ergo::studio::project;
namespace fs    = std::filesystem;
namespace jsonm = ergo::common::jsonm;

namespace {

fs::path fresh_dir(const std::string& tag) {
    static std::atomic<int> n{0};
    const fs::path dir = fs::temp_directory_path() / ("ergo-domains-" + tag + "-" + std::to_string(++n));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    return dir;
}

void write(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << text;
}

using Ids = std::vector<std::string>;

DomainSet set_of(std::initializer_list<const char*> texts) {
    DomainSet s;
    for (const char* t : texts) {
        std::string err;
        auto d = parse_domain(t, "mem.json", err);
        if (d) s.domains.push_back(*d);
    }
    return s;
}

const Ids kLoaded = {"studio", "web", "variable", "lesson", "play", "tuning", "particle", "log"};

class Plain final : public host::IPlugin, public host::IPluginHttp, public host::IPluginSocket {
public:
    explicit Plain(std::string id) : info_{std::move(id), "T", "", ""} {}
    const host::PluginInfo& info() const override { return info_; }
    host::IPluginHttp*   http() override { return this; }
    host::IPluginHealth* health() override { return nullptr; }
    host::IPluginSocket* socket() override { return this; }
    net::HttpResponse handle(const net::HttpRequest&, const std::string&) override {
        return net::HttpResponse::json(200, "{}");
    }
    net::WsHandlers on_open(const net::HttpRequest&, std::shared_ptr<net::IWsConnection>) override { return {}; }

private:
    host::PluginInfo info_;
};

host::PluginFactory make(const char* id) {
    return [id](const host::LogFn&) -> std::unique_ptr<host::IPlugin> { return std::make_unique<Plain>(id); };
}

const host::LogFn kQuiet = [](const std::string&, const std::string&) {};

net::HttpRequest get(const std::string& path) {
    net::HttpRequest r;
    r.method          = "GET";
    r.path            = path;
    r.target          = path;
    r.headers["host"] = "127.0.0.1:5170";
    return r;
}

/// A selection the test turns by hand.
class Only final : public host::IPluginSelection {
public:
    explicit Only(Ids ids) : ids_(std::move(ids)) {}
    bool enabled(const std::string& id) const override {
        return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
    }
    uint64_t revision() const override { return 1; }

private:
    Ids ids_;
};

class Next final : public net::IHttpHandler {
public:
    net::HttpResponse handle(const net::HttpRequest&) override { return net::HttpResponse::json(200, "{}"); }
};

LauncherDeps deps_with(const std::string& domain, Ids plugins) {
    LauncherDeps d;
    d.probe = [domain, plugins](const fs::path& source, std::string&) -> std::optional<ProjectRef> {
        ProjectRef r{source.generic_u8string(), source.stem().u8string(), "", "other", domain};
        r.plugins = plugins;
        return r;
    };
    d.now = [] { return std::string("2026-12-13T00:00:00Z"); };
    return d;
}

} // namespace

// ---- domain files ---------------------------------------------------------------------

TEST(Domain, ParsesAFile) {
    std::string err;
    auto d = parse_domain(R"({"id":"game","title":"G","extends":["base"],"plugins":["play","ludiars/acstage","play"],
                              "intake":[{"id":"x"}]})",
                          "game.json", err);
    ASSERT_TRUE(d.has_value());
    EXPECT_EQ(d->id, "game");
    EXPECT_EQ(d->title, "G");
    EXPECT_TRUE(d->extends == Ids{"base"});
    EXPECT_TRUE((d->plugins == Ids{"play", "ludiars/acstage"}));   // repeats dropped, pack ids allowed
    EXPECT_TRUE(d->intake.is_array());

    auto bare = parse_domain(R"({"id":"x"})", "x.json", err);
    ASSERT_TRUE(bare.has_value());
    EXPECT_EQ(bare->title, "x");   // the id stands in for a missing title
}

TEST(Domain, RefusesBrokenFiles) {
    std::string err;
    EXPECT_FALSE(parse_domain("[]", "a.json", err).has_value());
    EXPECT_FALSE(parse_domain(R"({"title":"no id"})", "a.json", err).has_value());
    EXPECT_FALSE(parse_domain(R"({"id":"Game"})", "a.json", err).has_value());          // not lowercase
    EXPECT_FALSE(parse_domain(R"({"id":"a/b"})", "a.json", err).has_value());           // '/' only in plugin ids
    EXPECT_FALSE(parse_domain(R"({"id":"a","plugins":"play"})", "a.json", err).has_value());
    EXPECT_FALSE(parse_domain(R"({"id":"a","plugins":["../x"]})", "a.json", err).has_value());
    EXPECT_FALSE(parse_domain(R"({"id":"a","extends":["a"]})", "a.json", err).has_value());
    EXPECT_FALSE(parse_domain(R"({"id":"a","intake":{}})", "a.json", err).has_value());
    EXPECT_FALSE(parse_domain(R"({"id":"a","title":3})", "a.json", err).has_value());
}

TEST(Domain, LaterFoldersReplaceEarlierOnesAndErrorsAreKept) {
    const fs::path shipped = fresh_dir("shipped");
    const fs::path home    = fresh_dir("home");
    const fs::path pack    = fresh_dir("pack");
    write(shipped / "game.json", R"({"id":"game","plugins":["play"]})");
    write(shipped / "lesson.json", R"({"id":"lesson","plugins":["lesson"]})");
    write(shipped / "notes.txt", "not a domain");
    write(home / "game.json", R"({"id":"game","plugins":["play","tuning"]})");
    write(home / "twin.json", R"({"id":"lesson","plugins":["x"]})");
    write(home / "zz-twin.json", R"({"id":"lesson","plugins":["y"]})");   // same id twice in one folder
    write(home / "broken.json", "{");
    write(pack / "ac.domain.json", R"({"id":"ac","plugins":["ludiars/acstage"]})");
    write(pack / "ac.studio.json", R"({"name":"a profile, not a domain"})");

    const DomainSet set =
        load_domains({{shipped, ".json"}, {home, ".json"}, {"/no/such/dir", ".json"}, {pack, ".domain.json"}});
    ASSERT_TRUE(set.find("game") != nullptr);
    EXPECT_TRUE((set.find("game")->plugins == Ids{"play", "tuning"}));
    ASSERT_TRUE(set.find("lesson") != nullptr);
    EXPECT_TRUE(set.find("lesson")->plugins == Ids{"x"});
    ASSERT_TRUE(set.find("ac") != nullptr);
    EXPECT_EQ(set.domains.size(), 3u);
    EXPECT_EQ(set.errors.size(), 2u);   // broken.json, zz-twin.json
}

TEST(Domain, StudioFoldersAreShippedThenHomeThenPacks) {
    const auto f = studio_domain_folders("/exe", "/home/me", "/p1;;/p2");
    ASSERT_EQ(f.size(), 4u);
    EXPECT_TRUE(f[0].dir == fs::path("/exe") / "domains");
    EXPECT_EQ(f[0].suffix, ".json");
    EXPECT_TRUE(f[1].dir == fs::path("/home/me") / "domains");
    EXPECT_TRUE(f[2].dir == fs::path("/p1"));
    EXPECT_EQ(f[2].suffix, ".domain.json");
    EXPECT_TRUE(f[3].dir == fs::path("/p2"));
}

TEST(Domain, ShippedDomainsAreValidAndResolve) {
    const DomainSet set = load_domains({{fs::u8path(ERGO_STUDIO_DOMAINS_DIR), ".json"}});
    EXPECT_TRUE(set.errors.empty());
    for (const char* id : {"base", "lesson", "game", "cglive"}) {
        ASSERT_TRUE(set.find(id) != nullptr);
        const PluginPlan plan = plan_plugins(set, id, {}, {});
        EXPECT_TRUE(plan.curated);
        EXPECT_TRUE(plan.notes.empty());
    }
    // Every domain uses the Studio's own plugins.
    const PluginPlan game = plan_plugins(set, "game", {}, {});
    EXPECT_TRUE(std::find(game.wanted.begin(), game.wanted.end(), "studio") != game.wanted.end());
    EXPECT_TRUE(std::find(game.wanted.begin(), game.wanted.end(), "web") != game.wanted.end());
}

// ---- the plan ---------------------------------------------------------------------------

TEST(PluginPlan, NoDomainAndNoPluginsUsesEverything) {
    const PluginPlan p = plan_plugins({}, "", {}, kLoaded);
    EXPECT_FALSE(p.curated);
    EXPECT_TRUE(p.enabled == kLoaded);
}

TEST(PluginPlan, AnUnknownDomainUsesEverythingAndSaysSo) {
    const PluginPlan p = plan_plugins(set_of({R"({"id":"game"})"}), "industrial", {}, kLoaded);
    EXPECT_FALSE(p.curated);
    EXPECT_TRUE(p.enabled == kLoaded);
    ASSERT_EQ(p.notes.size(), 1u);
}

TEST(PluginPlan, FollowsExtendsAndKeepsLoadOrder) {
    const DomainSet s = set_of({R"({"id":"base","plugins":["studio","web"]})",
                                R"({"id":"lesson","extends":["base"],"plugins":["tuning","lesson","play"]})"});
    const PluginPlan p = plan_plugins(s, "lesson", {}, kLoaded);
    EXPECT_TRUE(p.curated);
    EXPECT_TRUE((p.wanted == Ids{"studio", "web", "tuning", "lesson", "play"}));
    EXPECT_TRUE((p.enabled == Ids{"studio", "web", "lesson", "play", "tuning"}));   // load order
    EXPECT_TRUE(p.missing.empty());
}

TEST(PluginPlan, TheProfileAddsPluginsAndMissingOnesAreNamed) {
    const DomainSet s = set_of({R"({"id":"lesson","plugins":["lesson"]})"});
    const PluginPlan p = plan_plugins(s, "lesson", {"particle", "ludiars/acstage"}, kLoaded);
    EXPECT_TRUE((p.enabled == Ids{"lesson", "particle"}));
    EXPECT_TRUE(p.missing == Ids{"ludiars/acstage"});
}

TEST(PluginPlan, ProfilePluginsAloneCurate) {
    const PluginPlan p = plan_plugins({}, "", {"play"}, kLoaded);
    EXPECT_TRUE(p.curated);
    EXPECT_TRUE(p.enabled == Ids{"play"});
}

TEST(PluginPlan, LoopsAndUnknownParentsAreCutAndNoted) {
    const DomainSet s = set_of({R"({"id":"a","extends":["b"],"plugins":["play"]})",
                                R"({"id":"b","extends":["a","nope"],"plugins":["log"]})"});
    const PluginPlan p = plan_plugins(s, "a", {}, kLoaded);
    EXPECT_TRUE(p.curated);
    EXPECT_TRUE((p.wanted == Ids{"log", "play"}));
    EXPECT_EQ(p.notes.size(), 2u);
}

TEST(PluginPlan, JsonCarriesEveryList) {
    const PluginPlan p = plan_plugins(set_of({R"({"id":"g","plugins":["play","x"]})"}), "g", {}, kLoaded);
    const jsonm::JsonValue j = plan_json(p);
    EXPECT_TRUE(j.find("curated")->as_bool());
    EXPECT_EQ(j.find("domain")->as_string(), "g");
    EXPECT_EQ(j.find("enabled")->a->size(), 1u);
    EXPECT_EQ((*j.find("missing")->a)[0].as_string(), "x");
}

// ---- the host and the open project ------------------------------------------------------

TEST(PluginSelection, TheHostServesOnlyTheSelectedPlugins) {
    host::PluginHost h(host::instantiate_plugins({make("play"), make("tuning")}, {}, kQuiet), kQuiet);
    EXPECT_EQ(h.handle(get("/tuning/api/x")).status, 200);   // no selection: everything
    h.set_selection(std::make_shared<Only>(Ids{"play"}));
    EXPECT_EQ(h.handle(get("/play/api/x")).status, 200);
    EXPECT_EQ(h.handle(get("/tuning/api/x")).status, 404);
    EXPECT_TRUE(h.accepts("play"));
    EXPECT_FALSE(h.accepts("tuning"));
    EXPECT_EQ(h.active_plugins().size(), 1u);
    EXPECT_EQ(h.plugins().size(), 2u);   // still loaded
    jsonm::JsonValue list;
    ASSERT_TRUE(jsonm::parse(h.handle(get("/api/plugins")).body, list));
    EXPECT_EQ(list.find("plugins")->a->size(), 1u);
    ASSERT_TRUE(jsonm::parse(h.handle(get("/api/health")).body, list));
    EXPECT_EQ(list.find("plugins")->a->size(), 1u);
}

TEST(PluginSelection, FollowsTheOpenProject) {
    OpenProject open;
    int reads = 0;
    ProjectPlugins sel(open,
                       [&reads] {
                           ++reads;
                           return set_of({R"({"id":"lesson","plugins":["lesson","play"]})"});
                       },
                       kLoaded);
    EXPECT_TRUE(sel.enabled("particle"));   // nothing open: everything
    EXPECT_FALSE(sel.plan().curated);

    ProjectRef lesson{"/p/a.json", "a", "/p", "other", "lesson"};
    lesson.plugins = {"tuning"};
    open.open(lesson);
    EXPECT_TRUE(sel.enabled("lesson"));
    EXPECT_TRUE(sel.enabled("tuning"));
    EXPECT_FALSE(sel.enabled("particle"));
    EXPECT_EQ(reads, 1);   // read once per open, not per request
    EXPECT_TRUE(sel.enabled("play"));
    EXPECT_EQ(reads, 1);

    open.close();
    EXPECT_TRUE(sel.enabled("particle"));
    EXPECT_EQ(sel.revision(), open.revision());
}

TEST(PluginSelection, TheLauncherShowsThePlanAndTheDomains) {
    const fs::path dir = fresh_dir("routes");
    write(dir / "a.json", "{}");
    OpenProject open;
    Launcher l(ProjectCatalog(dir / "recent.json"), open, deps_with("lesson", {"ludiars/acstage"}));
    ProjectPlugins sel(open, [] { return set_of({R"({"id":"lesson","plugins":["lesson"]})"}); }, kLoaded);
    Next next;
    LauncherRoutes routes(l, next, &sel);

    std::string err;
    ASSERT_TRUE(l.open((dir / "a.json").u8string(), err));
    jsonm::JsonValue v;
    ASSERT_TRUE(jsonm::parse(routes.handle(get("/api/launcher/projects")).body, v));
    const jsonm::JsonValue* plan = v.find("open")->find("plugins");
    ASSERT_TRUE(plan != nullptr);
    EXPECT_TRUE(plan->find("curated")->as_bool());
    EXPECT_EQ((*plan->find("missing")->a)[0].as_string(), "ludiars/acstage");

    ASSERT_TRUE(jsonm::parse(routes.handle(get("/api/launcher/domains")).body, v));
    EXPECT_EQ(v.find("domains")->a->size(), 1u);
    EXPECT_EQ((*v.find("domains")->a)[0].find("id")->as_string(), "lesson");

    LauncherRoutes bare(l, next);
    EXPECT_EQ(bare.handle(get("/api/launcher/domains")).status, 404);
}

// ---- the intake ---------------------------------------------------------------------------

namespace {

class MemProbe final : public FileProbe {
public:
    explicit MemProbe(std::vector<std::string> paths) : paths_(std::move(paths)) {}
    bool exists(const std::string& rel) const override {
        return std::find(paths_.begin(), paths_.end(), rel) != paths_.end();
    }
    std::optional<std::string> read(const std::string&) const override { return std::nullopt; }

private:
    std::vector<std::string> paths_;
};

const char* kIntakeBase = R"({"id":"base","intake":[
  {"id":"profile","title":"P","any_of":["tools/{slug}.json"],"make":"template",
   "files":[{"path":"tools/{slug}.json","text":"{\"name\":\"{name}\",\"style\":\"{style}\"}"}]},
  {"id":"catalog","any_of":["catalog.yaml"],"make":"template","files":[{"path":"catalog.yaml","text":"x"}]}
]})";
const char* kIntakeGame = R"({"id":"game","extends":["base"],"intake":[
  {"id":"catalog","any_of":["catalog.yaml","catalog.yml"],"make":"template","files":[{"path":"catalog.yaml","text":"game"}]},
  {"id":"unity-only","any_of":["Packages/remote"],"styles":["unity"],"make":"ai","how":"AI"},
  {"id":"remote","any_of":["remote.cpp"],"make":"ai","how":"Cc"},
  {"id":"revisor","make":"external","how":"Revisor"}
]})";

IntakeState state_of(const std::vector<IntakeItem>& items, const std::string& id) {
    for (const auto& i : items)
        if (i.check.id == id) return i.state;
    return static_cast<IntakeState>(99);   // no item: equals no state
}

} // namespace

TEST(Intake, ChecksFollowExtendsAndALaterIdReplaces) {
    std::vector<std::string> errors;
    const auto checks = intake_checks(set_of({kIntakeBase, kIntakeGame}), "game", errors);
    EXPECT_TRUE(errors.empty());
    ASSERT_EQ(checks.size(), 5u);
    EXPECT_EQ(checks[0].id, "profile");
    EXPECT_EQ(checks[0].domain, "base");
    EXPECT_EQ(checks[1].id, "catalog");
    EXPECT_EQ(checks[1].domain, "game");   // replaced in place
    EXPECT_EQ(checks[1].any_of.size(), 2u);
    EXPECT_TRUE(intake_checks(set_of({kIntakeBase}), "nothing", errors).empty());
}

TEST(Intake, BadChecksAreSkippedAndDescribed) {
    jsonm::JsonValue a;
    ASSERT_TRUE(jsonm::parse(R"([
      {"id":"Bad id","any_of":["a"],"make":"ai"},
      {"id":"up","any_of":["../x"],"make":"ai"},
      {"id":"abs","any_of":["/etc/x"],"make":"ai"},
      {"id":"kind","any_of":["a"],"make":"magic"},
      {"id":"style","any_of":["a"],"styles":["cobol"],"make":"ai"},
      {"id":"nofiles","any_of":["a"],"make":"template"},
      {"id":"nolook","make":"template","files":[{"path":"a","text":""}]},
      {"id":"ok","any_of":["a"],"make":"ai"},
      {"id":"ok","any_of":["b"],"make":"ai"}
    ])", a));
    std::vector<std::string> errors;
    const auto checks = parse_intake(a, "d", errors);
    ASSERT_EQ(checks.size(), 1u);
    EXPECT_EQ(checks[0].id, "ok");
    EXPECT_EQ(checks[0].any_of[0], "a");
    EXPECT_EQ(errors.size(), 8u);
}

TEST(Intake, InspectSortsPresentCreatableMissingAndElsewhere) {
    std::vector<std::string> errors;
    const auto checks = intake_checks(set_of({kIntakeBase, kIntakeGame}), "game", errors);
    const MemProbe probe({"catalog.yml", "tools/my-game.json"});
    const IntakeProject project{"My Game", "cpp-ludiars"};
    auto items = inspect_intake(checks, probe, project);
    EXPECT_EQ(state_of(items, "profile"), IntakeState::present);   // {slug} filled in
    EXPECT_EQ(items[0].found, "tools/my-game.json");
    EXPECT_EQ(state_of(items, "catalog"), IntakeState::present);
    EXPECT_EQ(items[1].found, "catalog.yml");
    EXPECT_EQ(state_of(items, "unity-only"), IntakeState::not_applicable);
    EXPECT_EQ(state_of(items, "remote"), IntakeState::missing);
    EXPECT_EQ(state_of(items, "revisor"), IntakeState::elsewhere);

    items = inspect_intake(checks, MemProbe({}), project);
    EXPECT_EQ(state_of(items, "profile"), IntakeState::creatable);
    EXPECT_EQ(state_of(items, "catalog"), IntakeState::creatable);

    const jsonm::JsonValue json = intake_json(items);
    EXPECT_EQ((*json.a)[0].find("state")->as_string(), "creatable");
    EXPECT_EQ((*json.a)[0].find("make")->as_string(), "template");
    EXPECT_EQ((*json.a)[4].find("how")->as_string(), "Revisor");
}

TEST(Intake, FilesAreFilledInAndOnlyTheAskedOnes) {
    std::vector<std::string> errors;
    const auto checks = intake_checks(set_of({kIntakeBase, kIntakeGame}), "game", errors);
    const IntakeProject project{"My Game", "unity"};
    const MemProbe empty({});
    const auto items = inspect_intake(checks, empty, project);
    auto files = intake_files(items, {}, empty, project, errors);
    ASSERT_EQ(files.size(), 2u);
    EXPECT_EQ(files[0].path, "tools/my-game.json");
    EXPECT_EQ(files[0].text, "{\"name\":\"My Game\",\"style\":\"unity\"}");
    EXPECT_EQ(files[1].text, "game");
    files = intake_files(items, {"catalog"}, empty, project, errors);
    ASSERT_EQ(files.size(), 1u);
    EXPECT_EQ(files[0].path, "catalog.yaml");
    EXPECT_TRUE(intake_files(items, {"remote"}, empty, project, errors).empty());   // not a template
    EXPECT_TRUE(errors.empty());
}

TEST(Intake, WritingNeverReplacesAFileOrLeavesTheRoot) {
    const fs::path dir = fresh_dir("intake");
    write(dir / "keep.txt", "mine");
    std::vector<std::string> errors;
    const auto written = write_intake_files(
        dir, {{"a/b/new.json", "{}"}, {"keep.txt", "theirs"}, {"../out.txt", "x"}, {"C:/x", "x"}}, errors);
    ASSERT_EQ(written.size(), 1u);
    EXPECT_EQ(written[0], "a/b/new.json");
    EXPECT_EQ(errors.size(), 3u);
    std::ifstream keep(dir / "keep.txt");
    std::string text((std::istreambuf_iterator<char>(keep)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "mine");
    EXPECT_FALSE(fs::exists(dir.parent_path() / "out.txt"));
}

TEST(Intake, ShippedChecksAreValid) {
    const DomainSet set = load_domains({{fs::u8path(ERGO_STUDIO_DOMAINS_DIR), ".json"}});
    for (const char* id : {"base", "lesson", "game", "cglive"}) {
        std::vector<std::string> errors;
        intake_checks(set, id, errors);
        for (const auto& e : errors) std::cerr << e << "\n";
        EXPECT_TRUE(errors.empty());
    }
    std::vector<std::string> errors;
    const auto game = intake_checks(set, "game", errors);
    const auto items = inspect_intake(game, MemProbe({}), IntakeProject{"Sample", "cpp-ludiars"});
    const auto files = intake_files(items, {}, MemProbe({}), IntakeProject{"Sample", "cpp-ludiars"}, errors);
    ASSERT_FALSE(files.empty());
    EXPECT_EQ(files[0].path, "tools/studio_pack/sample.studio.json");
    jsonm::JsonValue profile;
    EXPECT_TRUE(jsonm::parse(files[0].text, profile));   // the profile template is JSON
    EXPECT_EQ(profile.find("name")->as_string(), "Sample");
}

TEST(Intake, TheLauncherInspectsPreviewsAndWritesFromThisMachineOnly) {
    const fs::path dir = fresh_dir("intake-routes");
    const fs::path root = dir / "root";
    fs::create_directories(root);
    write(dir / "a.json", "{}");
    OpenProject open;
    LauncherDeps d;
    d.probe = [root](const fs::path& source, std::string&) -> std::optional<ProjectRef> {
        ProjectRef r{source.generic_u8string(), "My Game", root.u8string(), "cpp-ludiars", "game"};
        r.plugins = {"ludiars/acstage"};
        r.plugin_sources["ludiars/acstage"] = "LUDIARS/AdventureCube:studio_pack@abc";
        return r;
    };
    d.now = [] { return std::string("2026-12-13T00:00:00Z"); };
    Launcher l(ProjectCatalog(dir / "recent.json"), open, d);
    ProjectPlugins sel(open, [] { return set_of({kIntakeBase, kIntakeGame}); }, kLoaded);
    Next next;
    LauncherRoutes routes(l, next, &sel);

    EXPECT_EQ(routes.handle(get("/api/launcher/intake")).status, 409);   // nothing open
    std::string err;
    ASSERT_TRUE(l.open((dir / "a.json").u8string(), err));
    jsonm::JsonValue v;
    ASSERT_TRUE(jsonm::parse(routes.handle(get("/api/launcher/intake")).body, v));
    EXPECT_EQ(v.find("items")->a->size(), 5u);
    EXPECT_EQ((*v.find("items")->a)[0].find("state")->as_string(), "creatable");
    ASSERT_EQ(v.find("plugins")->a->size(), 1u);
    EXPECT_EQ((*v.find("plugins")->a)[0].find("source")->as_string(), "LUDIARS/AdventureCube:studio_pack@abc");

    auto post = [&](const std::string& path, const std::string& body, net::Gate gate) {
        net::HttpRequest r = get(path);
        r.method = "POST";
        r.body   = body;
        r.gate   = gate;
        return routes.handle(r);
    };
    auto preview = post("/api/launcher/intake/preview", R"({"ids":["profile"]})", net::Gate::local);
    ASSERT_TRUE(jsonm::parse(preview.body, v));
    ASSERT_EQ(v.find("files")->a->size(), 1u);
    EXPECT_FALSE(fs::exists(root / "tools/my-game.json"));   // a preview writes nothing

    EXPECT_EQ(post("/api/launcher/intake/create", "{}", net::Gate::remote).status, 403);
    EXPECT_EQ(post("/api/launcher/intake/create", R"({"ids":7})", net::Gate::local).status, 400);
    auto created = post("/api/launcher/intake/create", "{}", net::Gate::local);
    ASSERT_TRUE(jsonm::parse(created.body, v));
    EXPECT_EQ(v.find("written")->a->size(), 2u);
    EXPECT_TRUE(fs::exists(root / "tools/my-game.json"));
    EXPECT_TRUE(fs::exists(root / "catalog.yaml"));

    ASSERT_TRUE(jsonm::parse(routes.handle(get("/api/launcher/intake")).body, v));
    EXPECT_EQ((*v.find("items")->a)[0].find("state")->as_string(), "present");
    EXPECT_EQ(routes.handle(get("/api/launcher/intake/create")).status, 405);
}
