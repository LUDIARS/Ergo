// Domains and the plugin set of the open project (spec/feature/tool/domains.md): domain files,
// the plan worked out from a domain and a profile, the host's selection, and the launcher's API.
#include "ergo/studio/host/plugin_host.h"
#include "ergo/studio/host/plugin_loader.h"
#include "ergo/studio/project/domain.h"
#include "ergo/studio/project/launcher.h"
#include "ergo/studio/project/launcher_routes.h"
#include "ergo/studio/project/project_plugins.h"

#include "ergo/common/json_min.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <fstream>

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
