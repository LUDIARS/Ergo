// The situation plugin's routes to the running game: `GET /api/live` and the relayed
// `POST /api/live/<op>`. Nothing here writes a file: a try reaches the game only, and what the
// game answers is passed back. Saving is the folder routes in situation_plugin.cpp.
#include "situation_plugin.h"

#include <array>

namespace ergo::studio::plugins::situation {

namespace {

net::HttpResponse refused(int status, const char* reason, const std::string& err) {
    return json_response(status, jobj({{"ok", jbool(false)}, {"reason", jstr(reason)}, {"err", jstr(err)}}));
}

std::string text_of(const JsonValue& body, const char* key) {
    const JsonValue* v = field(body, key);
    return v != nullptr ? v->as_string() : std::string();
}

/// {type} plus the members of `body` named in `keys` that are present.
JsonValue frame_with(const char* type, const JsonValue& body, std::initializer_list<const char*> keys) {
    JsonValue frame = jobj({{"type", jstr(type)}});
    for (const char* key : keys) {
        if (const JsonValue* v = field(body, key)) frame.set(key, deep_copy(*v));
    }
    return frame;
}

JsonValue game_json(const GameInfo& game) {
    JsonValue caps = JsonValue::make_array();
    for (const std::string& cap : game.caps) caps.push(jstr(cap));
    JsonValue reports = JsonValue::make_array();
    for (const JsonValue& report : game.reports) reports.push(report);
    return jobj({{"app", jstr(game.app)},
                 {"conn", jnum(static_cast<double>(game.conn))},
                 {"caps", caps},
                 {"set_hash", jstr(game.set_hash)},
                 {"state", game.state},
                 {"reports", reports}});
}

} // namespace

const SituationPlugin::LiveOp* SituationPlugin::find_op(const std::string& name) {
    // Fact overrides have no capability of their own: a game that can pin can override facts
    // (both need a development build with a runtime attached).
    static const std::array<LiveOp, 9> kOps{{
        {"pin", "pin", false},
        {"unpin", "pin", false},
        {"preview", "preview", false},
        {"preview_clear", "preview", false},
        {"fact", "pin", false},
        {"stage", "stage", false},
        {"stage_clear", "stage", false},
        {"capture", "capture", true},
        {"reload", "reload", false},
    }};
    for (const LiveOp& op : kOps) {
        if (name == op.name) return &op;
    }
    return nullptr;
}

net::HttpResponse SituationPlugin::live_snapshot() const {
    JsonValue games = JsonValue::make_array();
    for (const GameInfo& game : live_.games()) games.push(game_json(game));
    JsonValue requires_cap = JsonValue::make_object();
    for (const char* name : {"pin", "unpin", "preview", "preview_clear", "fact", "stage", "stage_clear", "capture", "reload"}) {
        requires_cap.set(name, jstr(find_op(name)->cap));
    }
    return json_response(200, jobj({{"games", games}, {"requires", requires_cap}}));
}

std::optional<JsonValue> SituationPlugin::live_frame(const std::string& op, const JsonValue& body,
                                                     std::string& err) const {
    if (op == "pin") return frame_with("pin", body, {"layer", "id"});
    if (op == "unpin") return frame_with("unpin", body, {"layer"});
    if (op == "preview") return frame_with("preview", body, {"values"});
    if (op == "preview_clear") return frame_with("preview_clear", body, {});
    if (op == "stage_clear") return frame_with("stage_clear", body, {});
    if (op == "reload") return frame_with("reload", body, {});
    if (op == "capture") return frame_with("capture_stage", body, {"id", "situation"});
    if (op == "fact") {
        // {"facts": {...}} overrides; {"clear": [names]} removes (an empty list removes all).
        if (const JsonValue* names = field(body, "clear")) {
            JsonValue frame = jobj({{"type", jstr("fact_clear")}});
            frame.set("facts", names->is_array() ? deep_copy(*names) : JsonValue::make_array());
            return frame;
        }
        return frame_with("fact_override", body, {"facts"});
    }
    // stage: the Studio reads the saved recipe and sends its content; the game opens no file.
    const SituationRoots where = roots();
    if (!where.configured()) {
        err = "the open project's profile has no \"situation\" folder";
        return std::nullopt;
    }
    const auto recipe = SituationStore(where).read_stage(text_of(body, "id"), err);
    if (!recipe) return std::nullopt;
    return jobj({{"type", jstr("stage")}, {"recipe", *recipe}});
}

net::HttpResponse SituationPlugin::live_route(const std::string& name, const JsonValue& body) {
    const LiveOp* op = find_op(name);
    if (op == nullptr) return refused(404, "unknown", "no live operation " + name);
    const auto game = live_.find(text_of(body, "app"));
    if (!game) return refused(409, "not_connected", "ゲームがつながっていません");
    if (!game->can(op->cap)) {
        return refused(409, "unsupported", "つながっているゲームはこの操作に対応していません (" + std::string(op->cap) + ")");
    }
    std::string err;
    auto frame = live_frame(name, body, err);
    if (!frame) return refused(400, "bad_request", err);
    return relay(*game, *op, std::move(*frame));
}

net::HttpResponse SituationPlugin::relay(const GameInfo& game, const LiveOp& op, JsonValue frame) {
    const uint64_t seq = live_.begin(game.conn, op.wants_recipe);
    frame.set("seq", jnum(static_cast<double>(seq)));
    clients_.send(game.conn, to_json(frame));
    const RelayOutcome outcome = live_.wait(seq, ack_timeout_);
    if (!outcome.answered) return refused(504, "timeout", "ゲームから時間内に返事がありませんでした");
    if (!outcome.ok) return refused(409, "refused", outcome.error.empty() ? "the game refused" : outcome.error);
    JsonValue out = jobj({{"ok", jbool(true)}, {"app", jstr(game.app)}});
    if (op.wants_recipe) out.set("recipe", outcome.recipe);
    return json_response(200, out);
}

} // namespace ergo::studio::plugins::situation
