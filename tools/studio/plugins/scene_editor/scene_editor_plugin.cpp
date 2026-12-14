#include "scene_editor_plugin.h"

namespace ergo::studio::plugins::scene_editor {
namespace {
const char* const kEngine = "engine";
const char* const kUi     = "ui";

std::string str_field(const JsonValue& msg, const char* key, bool* ok = nullptr) {
    const JsonValue* v = field(msg, key);
    if (ok) *ok = v && v->is_string();
    return v && v->is_string() ? v->s : std::string();
}
} // namespace

SceneEditorPlugin::SceneEditorPlugin(host::LogFn log, PfRead pf)
    : pf_(std::move(pf)), info_{"scene_editor", "Scene Editor",
            "Scene tree \xC2\xB7 actor inspector \xC2\xB7 live WS patch relay for ergo_scene clients",
            "\xF0\x9F\x8E\xAC"},
      log_(std::move(log)) {}

net::HttpResponse SceneEditorPlugin::handle(const net::HttpRequest& req, const std::string& sub) {
    if (req.method != "GET") return net::HttpResponse::json(405, "{\"ok\":false,\"err\":\"method not allowed\"}");
    if (pf_ && (sub == "/api/praeforma" || sub.rfind("/api/praeforma/", 0) == 0)) return pf_(sub);
    if (sub == "/api/health") return json_response(200, snapshot());
    if (sub == "/api/scenes") {
        std::lock_guard<std::mutex> lk(mtx_);
        return json_response(200, scene_list_json());
    }
    return net::HttpResponse::json(404, "{\"ok\":false,\"err\":\"not found\"}");
}

net::WsHandlers SceneEditorPlugin::on_open(const net::HttpRequest&, std::shared_ptr<net::IWsConnection> conn) {
    const uint64_t id = conn->id();
    clients_.add(std::move(conn));
    net::WsHandlers h;
    h.on_text  = [this, id](const std::string& t) { on_text(id, t); };
    h.on_close = [this, id] { on_close(id); };
    return h;
}

void SceneEditorPlugin::on_text(uint64_t id, const std::string& text) {
    const auto msg = parse_message(text);
    if (!msg) return;
    const std::string op = op_of(*msg);

    if (op == "hello") {
        const std::string role = str_field(*msg, "role");
        if (role == kEngine) {
            bool        has_app = false;
            std::string app     = str_field(*msg, "app", &has_app);
            if (!has_app) app = "anonymous";
            clients_.set_role(id, kEngine);
            {
                std::lock_guard<std::mutex> lk(mtx_);
                apps_[id] = app;
            }
            if (log_) log_("info", "[scene_editor] engine connected: " + app);
        } else if (role == kUi) {
            clients_.set_role(id, kUi);
            JsonValue list;
            {
                std::lock_guard<std::mutex> lk(mtx_);
                list = scene_list_json();
            }
            clients_.send(id, to_json(jobj({{"op", jstr("scenes")}, {"scenes", list}})));
        }
        return;
    }

    const std::string role = clients_.role(id);
    if (role == kEngine) {
        bool id_ok = false;
        const std::string scene_id = str_field(*msg, "id", &id_ok);
        if (!id_ok) return;
        std::string frame;
        if (op == "scene") {
            bool json_ok = false;
            const std::string json = str_field(*msg, "json", &json_ok);
            if (!json_ok) return;
            std::lock_guard<std::mutex> lk(mtx_);
            auto parsed = parse_scene(scene_id, json, apps_[id]);
            if (!parsed) return;
            const auto* matrices = field(*msg, "cameraMatrices");
            if (matrices && matrices->is_array() && matrices->a->size() == 32) {
                for (const auto& value : *matrices->a) {
                    if (!value.is_number()) { parsed->camera_matrices.clear(); break; }
                    parsed->camera_matrices.push_back(value.n);
                }
            }
            frame = to_json(jobj({{"op", jstr("scene_update")}, {"scene", to_json_value(*parsed)}}));
            scenes_[scene_id] = {std::move(*parsed), id};
        } else if (op == "scene_remove") {
            std::lock_guard<std::mutex> lk(mtx_);
            if (scenes_.erase(scene_id) == 0) return;
            frame = to_json(jobj({{"op", jstr("scene_removed")}, {"id", jstr(scene_id)}}));
        } else if (op == "saved") {
            const JsonValue* ok = field(*msg, "ok");
            SaveResult result{ok != nullptr && ok->as_bool(), str_field(*msg, "error")};
            std::lock_guard<std::mutex> lk(mtx_);
            const auto it = scenes_.find(scene_id);
            if (it == scenes_.end() || it->second.owner != id) return;   // only the owner answers
            saves_[scene_id] = result;
            frame = to_json(jobj({{"op", jstr("saved")}, {"id", jstr(scene_id)}, {"ok", jbool(result.ok)},
                                  {"error", jstr(result.error)}}));
        } else {
            return;
        }
        ++revision_;
        clients_.broadcast(frame, kUi);
    } else if (role == kUi && op == "patch") {
        const JsonValue* value = field(*msg, "value");
        patch(str_field(*msg, "scene_id"), str_field(*msg, "actor_id"), str_field(*msg, "field"),
              value ? *value : JsonValue::make_null());
    } else if (role == kUi && op == "actor_add") {
        const JsonValue* actor = field(*msg, "actor");
        const JsonValue  none  = JsonValue::make_object();
        const JsonValue& spec  = actor != nullptr && actor->is_object() ? *actor : none;
        add_actor(str_field(*msg, "scene_id"), str_field(*msg, "actor_id"), str_field(spec, "name"),
                  str_field(spec, "type"), str_field(spec, "parent"));
    } else if (role == kUi && op == "actor_remove") {
        remove_actor(str_field(*msg, "scene_id"), str_field(*msg, "actor_id"));
    } else if (role == kUi && op == "actor_duplicate") {
        duplicate_actor(str_field(*msg, "scene_id"), str_field(*msg, "actor_id"), str_field(*msg, "new_id"));
    } else if (role == kUi && op == "save") {
        save(str_field(*msg, "scene_id"));
    }
}

void SceneEditorPlugin::on_close(uint64_t id) {
    const bool was_engine = clients_.role(id) == kEngine;
    clients_.remove(id);
    if (!was_engine) return;
    std::vector<std::string> removed;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        apps_.erase(id);
        for (auto it = scenes_.begin(); it != scenes_.end();) {
            if (it->second.owner == id) { removed.push_back(it->first); it = scenes_.erase(it); }
            else ++it;
        }
    }
    if (!removed.empty()) ++revision_;
    for (const auto& sid : removed) {
        clients_.broadcast(to_json(jobj({{"op", jstr("scene_removed")}, {"id", jstr(sid)}})), kUi);
    }
}

bool SceneEditorPlugin::forward(const std::string& scene_id, JsonValue frame) {
    uint64_t owner = 0;
    {
        std::lock_guard<std::mutex> lk(mtx_);
        const auto it = scenes_.find(scene_id);
        if (it == scenes_.end()) return false;
        owner = it->second.owner;
    }
    frame.set("scene_id", jstr(scene_id));
    clients_.send(owner, to_json(frame));
    return true;
}

bool SceneEditorPlugin::patch(const std::string& scene_id, const std::string& actor_id, const std::string& f,
                              const JsonValue& value) {
    return forward(scene_id, jobj({{"op", jstr("patch")}, {"actor_id", jstr(actor_id)}, {"field", jstr(f)},
                                   {"value", value}}));
}

bool SceneEditorPlugin::add_actor(const std::string& scene_id, const std::string& actor_id, const std::string& name,
                                  const std::string& type, const std::string& parent) {
    if (actor_id.empty()) return false;
    return forward(scene_id, jobj({{"op", jstr("actor_add")}, {"actor_id", jstr(actor_id)},
                                   {"actor", jobj({{"name", jstr(name)}, {"type", jstr(type)}, {"parent", jstr(parent)}})}}));
}

bool SceneEditorPlugin::remove_actor(const std::string& scene_id, const std::string& actor_id) {
    if (actor_id.empty()) return false;
    return forward(scene_id, jobj({{"op", jstr("actor_remove")}, {"actor_id", jstr(actor_id)}}));
}

bool SceneEditorPlugin::duplicate_actor(const std::string& scene_id, const std::string& actor_id,
                                        const std::string& new_id) {
    if (actor_id.empty() || new_id.empty()) return false;
    return forward(scene_id, jobj({{"op", jstr("actor_duplicate")}, {"actor_id", jstr(actor_id)},
                                   {"new_id", jstr(new_id)}}));
}

bool SceneEditorPlugin::save(const std::string& scene_id) {
    return forward(scene_id, jobj({{"op", jstr("save")}}));
}

std::optional<SceneEditorPlugin::SaveResult> SceneEditorPlugin::last_save(const std::string& scene_id) const {
    std::lock_guard<std::mutex> lk(mtx_);
    const auto it = saves_.find(scene_id);
    if (it == saves_.end()) return std::nullopt;
    return it->second;
}

JsonValue SceneEditorPlugin::snapshot() const {
    std::lock_guard<std::mutex> lk(mtx_);
    return jobj({{"ok", jbool(true)}, {"scenes", jnum(static_cast<double>(scenes_.size()))},
                 {"clients", jnum(static_cast<double>(clients_.size()))}});
}

std::vector<SceneInfo> SceneEditorPlugin::scenes() const {
    std::lock_guard<std::mutex> lk(mtx_);
    std::vector<SceneInfo> out;
    for (const auto& [k, s] : scenes_) out.push_back(s.info);
    return out;
}

JsonValue SceneEditorPlugin::scene_list_json() const {
    JsonValue arr = JsonValue::make_array();
    for (const auto& [k, s] : scenes_) arr.push(to_json_value(s.info));
    return arr;
}

} // namespace ergo::studio::plugins::scene_editor
