#include "tables_plugin.h"

#include "../common/json_parse.h"
#include "../studio/endpoints.h"
#include "../tuning/tuning_store.h"

#include <set>

namespace ergo::studio::plugins::tables {
namespace fs = std::filesystem;

namespace {

net::HttpResponse fail(int status, const std::string& err) {
    return json_response(status, jobj({{"ok", jbool(false)}, {"err", jstr(err)}}));
}

std::string text_of(const JsonValue& v, const char* key) {
    const JsonValue* f = field(v, key);
    return f != nullptr && f->is_string() ? f->as_string() : std::string();
}

/// The value of `key`: the server puts the query in req.query; in-process callers may leave it in the path.
std::string query_value(const net::HttpRequest& req, const std::string& query, const std::string& key) {
    if (const auto it = req.query.find(key); it != req.query.end()) return it->second;
    std::size_t start = 0;
    while (start < query.size()) {
        const std::size_t end = query.find('&', start);
        const std::string pair = query.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (pair.rfind(key + "=", 0) == 0) return pair.substr(key.size() + 1);
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return {};
}

} // namespace

std::vector<OwnedTable> collect_tables(const std::vector<host::IPlugin*>& plugins, std::vector<std::string>& errors) {
    std::vector<OwnedTable> out;
    std::set<std::string>   ids;
    for (host::IPlugin* p : plugins) {
        host::IPluginDataTable* t = p->data_tables();
        if (t == nullptr) continue;
        for (auto& schema : t->tables()) {
            const std::string why = host::check_schema(schema);
            if (!why.empty()) {
                errors.push_back(p->info().id + ": " + why);
                continue;
            }
            if (!ids.insert(schema.id).second) {
                errors.push_back(p->info().id + ": table \"" + schema.id + "\" is already declared by another plugin");
                continue;
            }
            out.push_back({p->info().id, std::move(schema)});
        }
    }
    return out;
}

void TableSources::attach(Fn plugins) {
    std::lock_guard<std::mutex> lock(mtx_);
    plugins_ = std::move(plugins);
}

std::vector<OwnedTable> TableSources::tables(std::vector<std::string>& errors) const {
    Fn fn;
    {
        std::lock_guard<std::mutex> lock(mtx_);
        fn = plugins_;
    }
    return fn ? collect_tables(fn(), errors) : std::vector<OwnedTable>{};
}

TablesPlugin::TablesPlugin(std::shared_ptr<TableSources> sources, std::shared_ptr<const IProfileSource> profiles,
                           std::string studio_home, host::LiveLookup live, host::LogFn log)
    : info_{"tables", "データテーブル",
            "プラグインが宣言したデータテーブルを、形に沿って確かめながら編集し、版として保存・復元し、動いているアプリと比べる。",
            "\xF0\x9F\x93\x8B"},
      sources_(std::move(sources)),
      profiles_(std::move(profiles)),
      home_(std::move(studio_home)),
      live_(std::move(live)),
      log_(std::move(log)) {}

fs::path TablesPlugin::file_of(const std::string& table_id, std::string& err) const {
    const ProfileSet set = profiles_->profiles();
    std::string project = "_no_project";
    if (!set.profiles.empty()) {
        const WorkspaceProfile& p = set.profiles.front();
        if (const auto it = p.tables.find(table_id); it != p.tables.end()) return it->second;
        project = tuning::slug_of(p.name);
    }
    if (home_.empty()) {
        err = "the profile has no \"tables\" entry for " + table_id + " and the Studio home is unknown";
        return {};
    }
    return fs::u8path(home_) / "tables" / project / (table_id + ".jsonl");
}

std::optional<OwnedTable> TablesPlugin::find(const std::string& id) const {
    std::vector<std::string> errors;
    for (auto& t : sources_->tables(errors))
        if (t.schema.id == id) return t;
    return std::nullopt;
}

JsonValue TablesPlugin::snapshot() const {
    std::vector<std::string> errors;
    const auto tables = sources_->tables(errors);
    JsonValue errs = JsonValue::make_array();
    for (const auto& e : errors) errs.push(jstr(e));
    JsonValue out = jobj({{"ok", jbool(errors.empty())}, {"tables", jnum(static_cast<double>(tables.size()))},
                          {"schema_errors", errs}});
    if (!errors.empty()) out.set("err", jstr(errors.front()));
    return out;
}

net::HttpResponse TablesPlugin::handle(const net::HttpRequest& req, const std::string& sub) {
    const std::size_t q = sub.find('?');
    const std::string path  = sub.substr(0, q);
    const std::string query = q == std::string::npos ? std::string() : sub.substr(q + 1);
    if (path == "/api/health") return json_response(200, snapshot());
    const bool get = req.method == "GET";
    if (!get && req.gate == net::Gate::remote) return fail(403, "tables can only be changed from this machine");
    if (path == "/api/tables" && get) {
        std::vector<std::string> errors;
        JsonValue list = JsonValue::make_array();
        for (const auto& t : sources_->tables(errors)) {
            std::string err;
            const fs::path file = file_of(t.schema.id, err);
            std::size_t rows = 0, bad = 0;
            if (!file.empty()) {
                if (const auto text = store_.read(file, err)) {
                    const auto parsed = host::parse_rows(t.schema, *text);
                    rows = parsed.rows.size();
                    bad  = parsed.errors.size();
                }
            }
            list.push(jobj({{"id", jstr(t.schema.id)},
                            {"title", jstr(t.schema.title.empty() ? t.schema.id : t.schema.title)},
                            {"plugin", jstr(t.plugin)},
                            {"file", jstr(file.u8string())},
                            {"rows", jnum(static_cast<double>(rows))},
                            {"errors", jnum(static_cast<double>(bad))}}));
        }
        JsonValue errs = JsonValue::make_array();
        for (const auto& e : errors) errs.push(jstr(e));
        return json_response(200, jobj({{"tables", list}, {"schema_errors", errs}}));
    }
    if (path == "/api/table" && !get && req.method != "POST") return fail(405, "method not allowed");
    if (path == "/api/table" && req.method == "POST") return save(req);
    if (path == "/api/restore" && req.method == "POST") return restore(req);

    const std::string id = query_value(req, query, "id");
    const auto table = find(id);
    if (!table) return fail(404, "no table " + id);
    std::string err;
    const fs::path file = file_of(id, err);
    if (file.empty()) return fail(409, err);
    if (path == "/api/table" && get) {
        const auto text = store_.read(file, err);
        if (!text) return fail(500, err);
        const auto parsed = host::parse_rows(table->schema, *text);
        return json_response(200, jobj({{"schema", host::schema_json(table->schema)},
                                        {"plugin", jstr(table->plugin)},
                                        {"file", jstr(file.u8string())},
                                        {"rows", host::rows_json(parsed.rows)},
                                        {"errors", host::errors_json(parsed.errors)}}));
    }
    if (path == "/api/versions" && get) {
        JsonValue list = JsonValue::make_array();
        for (const auto& v : store_.versions(file, id)) {
            list.push(jobj({{"id", jstr(v.id)}, {"name", jstr(v.name)}, {"note", jstr(v.note)},
                            {"created", jstr(v.created)}, {"rows", jnum(static_cast<double>(v.rows))}}));
        }
        return json_response(200, jobj({{"versions", list}}));
    }
    if (path == "/api/version" && get) {
        const auto text = store_.version_text(file, id, query_value(req, query, "version"), err);
        if (!text) return fail(404, err);
        const auto version = host::parse_rows(table->schema, *text);
        const auto current_text = store_.read(file, err);
        const auto current = host::parse_rows(table->schema, current_text ? *current_text : std::string());
        return json_response(200, jobj({{"rows", host::rows_json(version.rows)},
                                        {"errors", host::errors_json(version.errors)},
                                        {"diff", host::diff_rows(table->schema, current.rows, version.rows)}}));
    }
    if (path == "/api/live" && get) {
        const auto text = store_.read(file, err);
        if (!text) return fail(500, err);
        const auto parsed = host::parse_rows(table->schema, *text);
        return json_response(200, jobj({{"cells", host::compare_live(table->schema, parsed.rows, live_)}}));
    }
    return fail(404, "not found");
}

net::HttpResponse TablesPlugin::save(const net::HttpRequest& req) {
    const auto body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    const std::string id = text_of(*body, "id");
    const auto table = find(id);
    if (!table) return fail(404, "no table " + id);
    const JsonValue* rows = field(*body, "rows");
    const auto checked = host::check_rows(table->schema, rows != nullptr ? *rows : JsonValue::make_null());
    if (!checked.errors.empty())
        return json_response(422, jobj({{"ok", jbool(false)}, {"err", jstr("some rows do not fit the table")},
                                        {"errors", host::errors_json(checked.errors)}}));
    std::string err;
    const fs::path file = file_of(id, err);
    if (file.empty()) return fail(409, err);
    std::lock_guard<std::mutex> lock(write_mtx_);
    const auto version = store_.save(table->schema, file, checked.rows, text_of(*body, "name"), text_of(*body, "note"),
                                     studio::now_iso_utc(), err);
    if (!version) return fail(500, err);
    if (log_) log_("info", "[tables] " + id + " saved as " + *version);
    return json_response(200, jobj({{"ok", jbool(true)}, {"version", jstr(*version)}, {"file", jstr(file.u8string())}}));
}

net::HttpResponse TablesPlugin::restore(const net::HttpRequest& req) {
    const auto body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    const std::string id = text_of(*body, "id"), version = text_of(*body, "version");
    const auto table = find(id);
    if (!table) return fail(404, "no table " + id);
    std::string err;
    const fs::path file = file_of(id, err);
    if (file.empty()) return fail(409, err);
    const auto text = store_.version_text(file, id, version, err);
    if (!text) return fail(404, err);
    const auto parsed = host::parse_rows(table->schema, *text);
    if (!parsed.errors.empty())   // the shape changed since that version was saved
        return json_response(422, jobj({{"ok", jbool(false)}, {"err", jstr("the version does not fit the table now")},
                                        {"errors", host::errors_json(parsed.errors)}}));
    std::lock_guard<std::mutex> lock(write_mtx_);
    const auto saved = store_.save(table->schema, file, parsed.rows, "restore " + version,
                                   "restored from " + version, studio::now_iso_utc(), err);
    if (!saved) return fail(500, err);
    if (log_) log_("info", "[tables] " + id + " restored from " + version + " as " + *saved);
    return json_response(200, jobj({{"ok", jbool(true)}, {"version", jstr(*saved)}}));
}

std::unique_ptr<host::IPlugin> make_tables_plugin(std::shared_ptr<TableSources> sources,
                                                  std::shared_ptr<const IProfileSource> profiles,
                                                  const std::string& studio_home, host::LiveLookup live,
                                                  const host::LogFn& log) {
    return std::make_unique<TablesPlugin>(std::move(sources), std::move(profiles), studio_home, std::move(live), log);
}

} // namespace ergo::studio::plugins::tables
