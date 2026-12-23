#include "situation_plugin.h"

#include "situation_files.h"
#include "situation_json.h"

#include "../common/json_parse.h"
#include "../common/mutation_guard.h"

namespace ergo::studio::plugins::situation {

namespace {

const char* const kNotConfigured =
    "the open project's profile has no \"situation\": {\"dir\": \"...\", \"scenes\": \"...\", \"assets\": \"...\"}";

net::HttpResponse fail(int status, const std::string& err) {
    return json_response(status, jobj({{"ok", jbool(false)}, {"err", jstr(err)}}));
}

std::string text_of(const JsonValue& body, const char* key) {
    const JsonValue* v = field(body, key);
    return v != nullptr ? v->as_string() : std::string();
}

std::string query_of(const net::HttpRequest& req, const char* key) {
    const auto it = req.query.find(key);
    return it == req.query.end() ? std::string() : it->second;
}

/// A store operation as the route's answer: {ok, file, findings} or {ok:false, err, findings}.
net::HttpResponse answer(const StoreAnswer& result) {
    JsonValue out = jobj({{"ok", jbool(result.ok())}, {"findings", findings_json(result.findings)}});
    if (result.ok()) out.set("file", jstr(result.file));
    else out.set("err", jstr(result.err));
    return json_response(result.status, out);
}

} // namespace

SituationPlugin::SituationPlugin(std::shared_ptr<const IProfileSource> profiles, host::LogFn log,
                                 std::chrono::milliseconds ack_timeout)
    : info_{"situation", "シチュエーション",
            "場面の定義 (条件・絵と音の値・要るアセット) を編集・検査・保存し、動いているゲームをその場面にして確かめる。",
            "\xF0\x9F\x8E\xAD", "game client: ws://{addr}/situation/ws (ergo_situation_link)"},
      profiles_(std::move(profiles)),
      log_(std::move(log)),
      ack_timeout_(ack_timeout) {}

SituationRoots SituationPlugin::roots() const {
    return profiles_ ? roots_of(profiles_->profiles()) : SituationRoots{};
}

JsonValue SituationPlugin::snapshot() const {
    const SituationRoots where = roots();
    return jobj({{"ok", jbool(true)},
                 {"configured", jbool(where.configured())},
                 {"games", jnum(static_cast<double>(live_.games().size()))}});
}

net::HttpResponse SituationPlugin::handle(const net::HttpRequest& req, const std::string& sub) {
    const std::string path = sub.substr(0, sub.find('?'));
    if (path == "/api/health") return json_response(200, snapshot());
    const bool reading = req.method == "GET";
    if (path == "/api/live" && reading) return live_snapshot();

    std::optional<JsonValue> body;
    if (!reading) {
        if (auto refusal = refuse_write(req, path, body)) return *refusal;
    }
    const std::string live_prefix = "/api/live/";
    if (path.rfind(live_prefix, 0) == 0) {
        if (reading) return fail(405, "method not allowed");
        return live_route(path.substr(live_prefix.size()), *body);
    }

    const SituationRoots where = roots();
    if (!where.configured()) {
        if (reading && path == "/api/set") {
            return json_response(200, jobj({{"configured", jbool(false)}, {"how", jstr(kNotConfigured)}}));
        }
        return json_response(409, jobj({{"ok", jbool(false)}, {"configured", jbool(false)}, {"err", jstr(kNotConfigured)}}));
    }
    SituationStore store(where);
    if (reading) return read_route(req, path, store);
    std::lock_guard<std::mutex> lock(write_mtx_);
    return write_route(path, *body, store);
}

std::optional<net::HttpResponse> SituationPlugin::refuse_write(const net::HttpRequest& req, const std::string& path,
                                                               std::optional<JsonValue>& body) {
    if (req.method != "POST") return fail(405, "method not allowed");
    if (req.gate == net::Gate::remote) return fail(403, "situations can only be changed from this machine");
    if (const auto why = check_mutation(req.method, req.header("host"), req.header("origin"), req.header("content-type"))) {
        if (log_) log_("warn", "[situation] rejected " + req.method + " " + path + ": " + *why);
        return fail(403, *why);
    }
    body = parse_json(req.body);
    if (!body || !body->is_object()) return fail(400, "body must be a JSON object");
    return std::nullopt;
}

net::HttpResponse SituationPlugin::read_route(const net::HttpRequest& req, const std::string& path,
                                              const SituationStore& store) {
    if (path == "/api/files") return list_files(req, store.roots());
    const ergo::situation::LoadResult loaded = store.load();
    if (path == "/api/set") return json_response(200, set_json(loaded));
    if (path == "/api/check") {
        return json_response(200, jobj({{"usable", jbool(loaded.ok())}, {"findings", findings_json(loaded.findings)}}));
    }
    if (path == "/api/stages") return json_response(200, jobj({{"stages", stages_json(*loaded.set)}}));
    if (path == "/api/lock") return json_response(200, jobj({{"entries", lock_json(*loaded.lock)}}));
    if (path == "/api/situation") {
        const std::string id   = query_of(req, "id");
        const JsonValue   body = definition_json(loaded, id);
        if (body.is_null()) return fail(404, "no situation " + id);
        return json_response(200, body);
    }
    return fail(404, "not found");
}

net::HttpResponse SituationPlugin::list_files(const net::HttpRequest& req, const SituationRoots& roots) const {
    const std::string kind = query_of(req, "kind");
    if (kind != "scenes" && kind != "assets") return fail(400, "kind must be scenes or assets");
    const bool scenes = kind == "scenes";
    const auto& root  = scenes ? roots.scenes : roots.assets;
    if (root.empty()) return fail(409, "the profile has no \"situation\".\"" + kind + "\" folder");
    const CandidateFiles found =
        list_candidates(root, scenes ? ".scene.json" : "", query_of(req, "q"), kMaxListedFiles);
    JsonValue files = JsonValue::make_array();
    for (const std::string& file : found.files) files.push(jstr(file));
    return json_response(200, jobj({{"kind", jstr(kind)}, {"files", files}, {"truncated", jbool(found.truncated)}}));
}

net::HttpResponse SituationPlugin::write_route(const std::string& path, const JsonValue& body, SituationStore& store) {
    StoreAnswer result;
    if (path == "/api/situation") {
        const JsonValue* definition = field(body, "definition");
        const JsonValue* create     = field(body, "create");
        result = store.save_definition(definition != nullptr ? *definition : JsonValue::make_null(),
                                       create != nullptr && create->as_bool());
    } else if (path == "/api/situation/delete") {
        result = store.delete_definition(text_of(body, "id"));
    } else if (path == "/api/stage") {
        const JsonValue* recipe = field(body, "recipe");
        result = store.save_stage(recipe != nullptr ? *recipe : JsonValue::make_null());
    } else if (path == "/api/stage/delete") {
        result = store.delete_stage(text_of(body, "id"));
    } else if (path == "/api/lock/assign") {
        result = store.assign(text_of(body, "asset"), text_of(body, "kind"), text_of(body, "file"), text_of(body, "name"));
    } else if (path == "/api/export") {
        result = store.export_pack();
    } else {
        return fail(404, "not found");
    }
    if (result.ok() && log_) log_("info", "[situation] wrote " + result.file + " (" + path + ")");
    return answer(result);
}

net::WsHandlers SituationPlugin::on_open(const net::HttpRequest&, std::shared_ptr<net::IWsConnection> conn) {
    const uint64_t id = conn->id();
    clients_.add(std::move(conn), "game");
    net::WsHandlers h;
    h.on_text = [this, id](const std::string& text) {
        if (text.size() > kMaxFrameBytes) return;
        const auto frame = parse_json(text);
        if (frame && frame->is_object()) live_.on_frame(id, *frame);
    };
    h.on_close = [this, id] {
        clients_.remove(id);
        live_.remove(id);
    };
    return h;
}

std::unique_ptr<host::IPlugin> make_situation_plugin(std::shared_ptr<const IProfileSource> profiles,
                                                     const host::LogFn& log) {
    return std::make_unique<SituationPlugin>(std::move(profiles), log);
}

} // namespace ergo::studio::plugins::situation
