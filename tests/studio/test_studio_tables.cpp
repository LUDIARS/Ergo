// Data tables (spec/feature/tool/data-tables.md): the shape, reading and checking rows, the JSON
// Lines form, diffs and the live comparison; the store's versions; the "tables" plugin's routes;
// the particle and look-dev tables.
#include "../../tools/studio/plugins/lookdev/lookdev_plugin.h"
#include "../../tools/studio/plugins/particle/particle_plugin.h"
#include "../../tools/studio/plugins/tables/table_store.h"
#include "../../tools/studio/plugins/tables/tables_plugin.h"

#include "ergo/studio/host/data_table.h"

#include <gtest/gtest.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <sstream>

using namespace ergo::studio;
using namespace ergo::studio::host;
namespace fs    = std::filesystem;
namespace jsonm = ergo::common::jsonm;

namespace {

fs::path fresh_dir(const std::string& tag) {
    static std::atomic<int> n{0};
    const fs::path dir = fs::temp_directory_path() / ("ergo-tables-" + tag + "-" + std::to_string(++n));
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

TableSchema enemies() {
    TableSchema t;
    t.id  = "game.enemies";
    t.key = "id";
    TableColumn hp{"hp", ColumnType::integer};
    hp.min = 1;
    hp.max = 999;
    hp.required = true;
    hp.bind = "balance.{key}.hp";
    TableColumn speed{"speed", ColumnType::number};
    speed.min = 0;
    speed.unit = "m/s";
    speed.default_value = JsonValue::make_number(1.5);
    TableColumn name{"label", ColumnType::text};
    TableColumn boss{"boss", ColumnType::boolean};
    TableColumn kind{"kind", ColumnType::choice};
    kind.choices = {"melee", "ranged"};
    t.columns = {hp, speed, name, boss, kind};
    return t;
}

/// A plugin that declares one table.
class TablePlugin final : public IPlugin, public IPluginDataTable {
public:
    TablePlugin(std::string id, std::vector<TableSchema> tables) : info_{std::move(id), "T", "", ""}, tables_(std::move(tables)) {}
    const PluginInfo& info() const override { return info_; }
    IPluginDataTable* data_tables() override { return this; }
    std::vector<TableSchema> tables() const override { return tables_; }

private:
    PluginInfo               info_;
    std::vector<TableSchema> tables_;
};

net::HttpRequest req(const std::string& method, const std::string& path, const std::string& body = {},
                     net::Gate gate = net::Gate::local) {
    net::HttpRequest r;
    r.method = method;
    const auto q = path.find('?');
    r.path = path.substr(0, q);
    if (q != std::string::npos) {
        const std::string query = path.substr(q + 1);
        std::size_t start = 0;
        while (start < query.size()) {
            const auto end = query.find('&', start);
            const std::string pair = query.substr(start, end == std::string::npos ? std::string::npos : end - start);
            const auto eq = pair.find('=');
            r.query[pair.substr(0, eq)] = eq == std::string::npos ? "" : pair.substr(eq + 1);
            if (end == std::string::npos) break;
            start = end + 1;
        }
    }
    r.body = body;
    r.gate = gate;
    return r;
}

} // namespace

// ---- the shape and the rows -------------------------------------------------------------

TEST(DataTable, ASchemaIsChecked) {
    EXPECT_EQ(check_schema(enemies()), "");
    TableSchema t = enemies();
    t.id = "Game";
    EXPECT_NE(check_schema(t), "");
    t = enemies();
    t.columns.push_back(t.columns[0]);
    EXPECT_NE(check_schema(t), "");   // repeated column
    t = enemies();
    t.columns[0].default_value = JsonValue::make_number(0);
    EXPECT_NE(check_schema(t), "");   // default below its own min
    t = enemies();
    t.columns[4].choices.clear();
    EXPECT_NE(check_schema(t), "");
    t = enemies();
    t.columns[1].min = 5;
    t.columns[1].max = 1;
    EXPECT_NE(check_schema(t), "");
}

TEST(DataTable, ReadsJsonLinesAndRefusesRowsThatDoNotFit) {
    const std::string text =
        "{\"id\":\"slime\",\"hp\":10,\"kind\":\"melee\"}\n"
        "\n"
        "{\"id\":\"orc\",\"hp\":1000}\n"                      // above max
        "{\"id\":\"bat\",\"hp\":3.5}\n"                       // not whole
        "{\"id\":\"imp\"}\n"                                  // hp required
        "{\"id\":\"elf\",\"hp\":5,\"mana\":3}\n"              // unknown column
        "{\"id\":\"slime\",\"hp\":2}\n"                       // repeated key
        "not json\r\n"
        "{\"hp\":4}\n"                                        // no key
        "{\"id\":\"ghost\",\"hp\":7,\"kind\":\"magic\",\"boss\":\"yes\"}\n";
    const TableRows r = parse_rows(enemies(), text);
    ASSERT_EQ(r.rows.size(), 1u);
    EXPECT_EQ(r.rows[0].at("speed").as_number(), 1.5);   // the default fills a missing cell
    ASSERT_EQ(r.errors.size(), 9u);                      // ghost has two
    EXPECT_EQ(r.errors[0].line, 8u);                     // "not json" (lines without a row object come first)
    EXPECT_EQ(r.errors[1].line, 3u);
    EXPECT_EQ(r.errors[1].key, "orc");
    EXPECT_EQ(r.errors[1].column, "hp");
}

TEST(DataTable, WritesKeyFirstThenTheDeclaredOrder) {
    TableRows r = check_rows(enemies(), parse(R"([{"kind":"ranged","hp":3,"id":"archer","label":"弓"}])"));
    ASSERT_TRUE(r.errors.empty());
    EXPECT_EQ(serialize_rows(enemies(), r.rows),
              "{\"id\":\"archer\",\"hp\":3,\"speed\":1.5,\"label\":\"弓\",\"kind\":\"ranged\"}\n");
    // Round trip.
    const TableRows back = parse_rows(enemies(), serialize_rows(enemies(), r.rows));
    EXPECT_TRUE(back.errors.empty());
    EXPECT_EQ(back.rows.size(), 1u);
    EXPECT_FALSE(check_rows(enemies(), parse("{}")).errors.empty());   // not an array
}

TEST(DataTable, DiffsVersionsByKey) {
    const auto before = check_rows(enemies(), parse(R"([{"id":"a","hp":1},{"id":"b","hp":2}])")).rows;
    const auto after  = check_rows(enemies(), parse(R"([{"id":"a","hp":5},{"id":"c","hp":3}])")).rows;
    const JsonValue d = diff_rows(enemies(), before, after);
    ASSERT_EQ(d.a->size(), 3u);
    EXPECT_EQ((*d.a)[0].find("column")->as_string(), "hp");    // a changed
    EXPECT_EQ((*d.a)[0].find("after")->as_number(), 5.0);
    EXPECT_TRUE((*d.a)[1].find("before")->is_null());          // c added
    EXPECT_TRUE((*d.a)[2].find("after")->is_null());           // b removed
}

TEST(DataTable, ComparesBoundCellsWithTheRunningApp) {
    const auto rows = check_rows(enemies(), parse(R"([{"id":"a","hp":10},{"id":"b","hp":20}])")).rows;
    const JsonValue c = compare_live(enemies(), rows, [](const std::string& var) -> std::optional<JsonValue> {
        if (var == "balance.a.hp") return JsonValue::make_number(10);
        return std::nullopt;
    });
    ASSERT_EQ(c.a->size(), 2u);   // only the bound column
    EXPECT_EQ((*c.a)[0].find("variable")->as_string(), "balance.a.hp");
    EXPECT_TRUE((*c.a)[0].find("same")->as_bool());
    EXPECT_FALSE((*c.a)[1].find("same")->as_bool());
    EXPECT_TRUE((*c.a)[1].find("live")->is_null());
}

// ---- the store -------------------------------------------------------------------------

TEST(TableStore, EverySaveIsANewVersionThenTheFile) {
    const fs::path dir  = fresh_dir("store");
    const fs::path file = dir / "data" / "enemies.jsonl";
    plugins::tables::TableStore store;
    std::string err;
    EXPECT_EQ(*store.read(file, err), "");   // not there yet
    const auto rows = check_rows(enemies(), parse(R"([{"id":"a","hp":1}])")).rows;
    const auto v1 = store.save(enemies(), file, rows, "first", "n", "2026-12-13T01:02:03Z", err);
    ASSERT_TRUE(v1.has_value());
    EXPECT_EQ(*v1, "20261213-010203-first");
    const auto v2 = store.save(enemies(), file, rows, "first", "", "2026-12-13T01:02:03Z", err);
    ASSERT_TRUE(v2.has_value());
    EXPECT_EQ(*v2, "20261213-010203-first-2");   // never rewrites a version
    EXPECT_EQ(read(file), serialize_rows(enemies(), rows));
    const auto list = store.versions(file, "game.enemies");
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].id, *v2);
    EXPECT_EQ(list[1].name, "first");
    EXPECT_EQ(list[1].rows, 1u);
    EXPECT_TRUE(store.version_text(file, "game.enemies", *v1, err).has_value());
    EXPECT_FALSE(store.version_text(file, "game.enemies", "../x", err).has_value());
    EXPECT_FALSE(store.version_text(file, "game.enemies", "nope", err).has_value());
}

// ---- the plugin ------------------------------------------------------------------------

TEST(TablesPlugin, ListsChecksSavesRestoresAndCompares) {
    const fs::path root = fresh_dir("plugin");
    write(root / "data" / "enemies.jsonl", "{\"id\":\"a\",\"hp\":10}\n{\"id\":\"b\",\"hp\":0}\n");
    plugins::ProfileSet set;
    plugins::WorkspaceProfile profile;
    profile.name = "demo";
    profile.root = root;
    profile.tables["game.enemies"] = root / "data" / "enemies.jsonl";
    set.profiles.push_back(profile);
    auto profiles = std::make_shared<plugins::FixedProfiles>(set);

    TablePlugin owner("game", {enemies()});
    TableSchema broken = enemies();
    broken.id = "BAD";
    TablePlugin bad("bad", {broken});
    auto sources = std::make_shared<plugins::tables::TableSources>();
    sources->attach([&] { return std::vector<IPlugin*>{&owner, &bad}; });
    plugins::tables::TablesPlugin p(sources, profiles, (root / "home").u8string(),
                                    [](const std::string& v) -> std::optional<JsonValue> {
                                        if (v == "balance.a.hp") return JsonValue::make_number(12);
                                        return std::nullopt;
                                    },
                                    {});

    JsonValue v = parse(p.handle(req("GET", "/api/tables"), "/api/tables").body);
    ASSERT_EQ(v.find("tables")->a->size(), 1u);
    EXPECT_EQ((*v.find("tables")->a)[0].find("rows")->as_number(), 1.0);
    EXPECT_EQ((*v.find("tables")->a)[0].find("errors")->as_number(), 1.0);   // b has hp 0
    EXPECT_EQ(v.find("schema_errors")->a->size(), 1u);
    EXPECT_FALSE(p.snapshot().find("ok")->as_bool());

    v = parse(p.handle(req("GET", "/api/table?id=game.enemies"), "/api/table").body);
    EXPECT_EQ(v.find("schema")->find("key")->as_string(), "id");
    EXPECT_EQ((*v.find("errors")->a)[0].find("line")->as_number(), 2.0);
    EXPECT_EQ(p.handle(req("GET", "/api/table?id=nope"), "/api/table").status, 404);

    // A row that does not fit is refused with where and why; nothing is written.
    auto bad_save = p.handle(req("POST", "/api/table", R"({"id":"game.enemies","rows":[{"id":"a","hp":-1}]})"), "/api/table");
    EXPECT_EQ(bad_save.status, 422);
    EXPECT_EQ((*parse(bad_save.body).find("errors")->a)[0].find("column")->as_string(), "hp");
    EXPECT_EQ(p.handle(req("POST", "/api/table", R"({"id":"game.enemies","rows":[]})", net::Gate::remote), "/api/table")
                  .status,
              403);

    auto saved = p.handle(req("POST", "/api/table", R"({"id":"game.enemies","name":"tune","rows":[{"id":"a","hp":20}]})"),
                          "/api/table");
    ASSERT_EQ(saved.status, 200);
    const std::string first = parse(saved.body).find("version")->as_string();
    EXPECT_EQ(read(root / "data" / "enemies.jsonl"), "{\"id\":\"a\",\"hp\":20,\"speed\":1.5}\n");
    p.handle(req("POST", "/api/table", R"({"id":"game.enemies","name":"more","rows":[{"id":"a","hp":30}]})"), "/api/table");

    v = parse(p.handle(req("GET", "/api/versions?id=game.enemies"), "/api/versions").body);
    EXPECT_EQ(v.find("versions")->a->size(), 2u);
    v = parse(p.handle(req("GET", "/api/version?id=game.enemies&version=" + first), "/api/version").body);
    ASSERT_EQ(v.find("diff")->a->size(), 1u);   // 30 now, 20 in the first version
    EXPECT_EQ((*v.find("diff")->a)[0].find("before")->as_number(), 30.0);

    ASSERT_EQ(p.handle(req("POST", "/api/restore", R"({"id":"game.enemies","version":")" + first + "\"}"), "/api/restore")
                  .status,
              200);
    EXPECT_EQ(read(root / "data" / "enemies.jsonl"), "{\"id\":\"a\",\"hp\":20,\"speed\":1.5}\n");
    v = parse(p.handle(req("GET", "/api/versions?id=game.enemies"), "/api/versions").body);
    EXPECT_EQ(v.find("versions")->a->size(), 3u);   // the restore is a new version

    v = parse(p.handle(req("GET", "/api/live?id=game.enemies"), "/api/live").body);
    ASSERT_EQ(v.find("cells")->a->size(), 1u);
    EXPECT_EQ((*v.find("cells")->a)[0].find("live")->as_number(), 12.0);
    EXPECT_FALSE((*v.find("cells")->a)[0].find("same")->as_bool());
}

TEST(TablesPlugin, WithoutAProfileEntryTheTableLivesUnderTheStudioHome) {
    plugins::ProfileSet set;
    plugins::WorkspaceProfile profile;
    profile.name = "My Game";
    set.profiles.push_back(profile);
    auto sources = std::make_shared<plugins::tables::TableSources>();
    plugins::tables::TablesPlugin p(sources, std::make_shared<plugins::FixedProfiles>(set), "/home/x", {}, {});
    std::string err;
    EXPECT_TRUE(p.file_of("game.enemies", err) == fs::u8path("/home/x") / "tables" / "My-Game" / "game.enemies.jsonl");
    plugins::tables::TablesPlugin homeless(sources, std::make_shared<plugins::FixedProfiles>(set), "", {}, {});
    EXPECT_TRUE(homeless.file_of("game.enemies", err).empty());
    EXPECT_FALSE(err.empty());
}

// ---- the tables of the built-in plugins -------------------------------------------------

TEST(PluginTables, ParticleEffectsFollowTheRanges) {
    const TableSchema t = plugins::particle::particle_effects_table();
    EXPECT_EQ(check_schema(t), "");
    const TableColumn* rate = t.column("emission.rate");
    ASSERT_TRUE(rate != nullptr);
    EXPECT_TRUE(rate->min.has_value() && rate->max.has_value());
    EXPECT_TRUE(rate->default_value.is_number());
    // A row with only a name gets every default and fits.
    const TableRows r = check_rows(t, parse(R"([{"name":"spark"}])"));
    EXPECT_TRUE(r.errors.empty());
    EXPECT_FALSE(check_rows(t, parse(R"([{"name":"x","emission.rate":100000}])")).errors.empty());
}

TEST(PluginTables, LookdevColumnsAreTheGamesScalarLookVariables) {
    using plugins::lookdev::LookVariable;
    std::vector<LookVariable> vars = {
        {"look.exposure", "float", parse(R"({"min":-4,"max":4,"category":"look/Camera","unit":"EV"})")},
        {"look.shadows", "bool", parse(R"({"category":"look/Light"})")},
        {"look.samples", "int32", parse(R"({"min":1,"max":64})")},
        {"look.tint", "color", parse("{}")},                                    // not a column
        {"look.capture_request", "string", parse(R"({"category":"look/Capture"})")},
        {"look.flash", "float", parse(R"({"category":"look/Capture"})")},     // capture group
        {"balance.hp", "int32", parse("{}")},                                   // not a look variable
    };
    const TableSchema t = plugins::lookdev::lookdev_looks_table(vars);
    EXPECT_EQ(check_schema(t), "");
    ASSERT_EQ(t.columns.size(), 3u);
    EXPECT_EQ(t.columns[0].bind, "look.exposure");
    EXPECT_EQ(t.columns[0].unit, "EV");
    EXPECT_TRUE(t.columns[1].type == ColumnType::boolean);
    EXPECT_TRUE(t.columns[2].type == ColumnType::integer);
    EXPECT_EQ(check_schema(plugins::lookdev::lookdev_looks_table({})), "");   // no game: no columns, still a table
}
