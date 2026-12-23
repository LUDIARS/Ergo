#include "situation_view.h"

#include "json_render.h"
#include "plugins/situation/situation_plugin.h"

namespace ergo::studio::views {
namespace jm    = ergo::common::jsonm;
namespace model = situation_model;

namespace {

jm::JsonValue str(const std::string& s) { return jm::JsonValue::make_string(s); }

const jm::JsonValue* array_of(const jm::JsonValue& object, const char* key) {
    const jm::JsonValue* v = object.find(key);
    return v != nullptr && v->is_array() ? v : nullptr;
}

double number_of(const jm::JsonValue& object, const char* key) {
    const jm::JsonValue* v = object.find(key);
    return v != nullptr ? v->as_number() : 0.0;
}

std::string count_text(const jm::JsonValue& object, const char* key) {
    return std::to_string(static_cast<long long>(number_of(object, key)));
}

/// "有効" / "候補" / "ピン留め" marks of definition `id` in a game's latest state.
std::string live_marks(const jm::JsonValue* game, const std::string& id) {
    const jm::JsonValue* state  = game != nullptr ? game->find("state") : nullptr;
    const jm::JsonValue* layers = state != nullptr && state->is_object() ? array_of(*state, "layers") : nullptr;
    if (layers == nullptr) return {};
    std::string out;
    for (const jm::JsonValue& layer : *layers->a) {
        if (text_of(layer, "active") == id) out += " [有効]";
        else if (text_of(layer, "candidate") == id) out += " [候補]";
        if (text_of(layer, "pinned") == id) out += " [ピン留め]";
    }
    return out;
}

/// One key as its label: title or key, type, range, default.
std::string key_label(const jm::JsonValue& key) {
    std::string out = text_of(key, "title").empty() ? text_of(key, "key") : text_of(key, "title") + " (" + text_of(key, "key") + ")";
    out += "  " + text_of(key, "type");
    const jm::JsonValue* lo = key.find("min");
    const jm::JsonValue* hi = key.find("max");
    if (lo != nullptr || hi != nullptr) {
        out += " " + (lo != nullptr ? model::value_text(*lo) : std::string()) + ".." +
               (hi != nullptr ? model::value_text(*hi) : std::string());
    }
    if (const jm::JsonValue* def = key.find("default")) out += "  既定 " + model::value_text(*def);
    return out;
}

} // namespace

SituationView::SituationView(host::IPlugin& plugin)
    : ApiView(plugin), live_source_(dynamic_cast<plugins::situation::SituationPlugin*>(&plugin)) {}

uint64_t SituationView::view_revision() const {
    return ApiView::view_revision() * 1000003ULL + (live_source_ != nullptr ? live_source_->live_revision() : 0);
}

void SituationView::on_first_show() { reload_all(); }

void SituationView::reload_all() {
    get("set", "/api/set");
    get("live", "/api/live");
    if (!selected_.empty()) reload_selected();
}

void SituationView::open(const std::string& id) {
    selected_ = id;
    tried_.clear();
    try_.clear();
    reload_selected();
}

void SituationView::reload_selected() {
    chosen_.clear();
    stage_text_.clear();
    fetch("situation", "GET", "/api/situation?id=" + url_encode(selected_), {}, [this](const ApiResult& r) {
        if (r.ok()) fresh_ = true;
    });
    touch();
}

void SituationView::take_loaded_definition() {
    if (!fresh_) return;
    fresh_ = false;
    const jm::JsonValue* definition = slot("situation").result.json.find("definition");
    fields_ = definition != nullptr ? model::fields_of(*definition) : model::DefinitionFields{};
}

void SituationView::render(ui::ViewBuilder& b) {
    b.title(plugin_.info().title);
    b.muted(plugin_.info().description);
    render_notice(b);
    if (!slot_state(b, "set")) return;
    const Json& set = slot("set").result.json;
    const jm::JsonValue* configured = set.find("configured");
    if (configured == nullptr || !configured->as_bool()) {
        b.label("開いているプロジェクトのプロフィールに situation の設定がありません", &b.theme().warn);
        b.paragraph("プロフィール (*.studio.json) に次の項目を足してください (どれも root からの相対パス):\n"
                    "\"situation\": {\"dir\": \"data/situation\", \"scenes\": \"data\", \"assets\": \"assets\"}");
        return;
    }
    refresh_live();
    // A try ends with the game it was sent to: what a game that left (or came back) was shown
    // is not on screen any more, so it is not offered for writing either.
    const Slot& live = slot("live");
    if (try_.end_unless(live.loaded && live.result.ok() ? model::connection_of(live.result.json, app_) : 0)) chosen_.clear();
    render_stale(b, set);
    render_list(b, set);
    if (!selected_.empty()) {
        take_loaded_definition();
        if (slot_state(b, "situation")) {
            render_detail(b, set);
            render_stages(b);
            render_assets(b);
        }
    }
    render_live(b);
}

void SituationView::render_stale(ui::ViewBuilder& b, const Json& set) {
    const Slot& live = slot("live");
    if (!live.loaded || !live.result.ok()) return;
    const std::string line = model::stale_set_line(set, live.result.json, app_);
    if (line.empty()) return;
    b.label(line, &b.theme().warn);
    live_button(b, "定義を読み直す", "reload", [this] { reload_game(); });
}

void SituationView::render_list(ui::ViewBuilder& b, const Json& set) {
    b.separator();
    b.label("一覧");
    render_list_tools(b, set);
    const jm::JsonValue* definitions = array_of(set, "definitions");
    if (definitions == nullptr || definitions->a->empty()) {
        b.muted("まだ定義がありません。上の欄に id を入れて「新しく作る」を押してください");
        return;
    }
    const jm::JsonValue* game = current_game();
    ui::ViewBuilder panel = b.panel(2);
    for (const jm::JsonValue& def : *definitions->a) {
        const std::string id = text_of(def, "id");
        if (!layer_filter_.empty() && text_of(def, "layer") != layer_filter_) continue;
        if (!search_.empty() && id.find(search_) == std::string::npos && text_of(def, "title").find(search_) == std::string::npos) continue;
        std::string detail = text_of(def, "layer") + " / 優先度 " + count_text(def, "priority") + " / 誤り " +
                             count_text(def, "errors") + " / 注意 " + count_text(def, "warnings") + " / 足りないアセット " +
                             count_text(def, "needs_missing") + " / レシピ " + count_text(def, "stages");
        panel.list_item(text_of(def, "title") + "  (" + id + ")" + live_marks(game, id), id == selected_, [this, id] { open(id); }, detail);
    }
}

void SituationView::render_list_tools(ui::ViewBuilder& b, const Json& set) {
    {
        ui::ViewBuilder layers = b.row(4);
        layers.button("すべて", [this] { layer_filter_.clear(); touch(); }, layer_filter_.empty());
        if (const jm::JsonValue* list = array_of(set, "layers")) {
            for (const jm::JsonValue& layer : *list->a) {
                const std::string id = text_of(layer, "id");
                layers.button(text_of(layer, "title"), [this, id] { layer_filter_ = id; touch(); }, id == layer_filter_);
            }
        }
        layers.text_field(search_, "名前で絞る", 200, [this] { touch(); });
    }
    {
        ui::ViewBuilder tools = b.row(6);
        tools.text_field(new_id_, "新しい id (小文字・数字・-)", 240);
        const jm::JsonValue set_copy = set;
        tools.button("新しく作る", [this, set_copy] { create(set_copy); }, false, true);
        tools.button("検査", [this] { get("check", "/api/check"); });
        tools.button("書き出し", [this] {
            fetch("export", "POST", "/api/export", "{}", [this](const ApiResult& r) {
                set_notice(r.ok() ? "書き出しました: " + text_of(r.json, "file") : r.error_text(), r.ok());
            });
        }, false, true);
        tools.button("読み直す", [this] { reload_all(); });
    }
    const Slot& exported = slot("export");
    if (exported.loaded && !exported.result.ok()) render_findings(b, exported.result.json.find("findings"), "書き出しを止めた誤り");
    const Slot& check = slot("check");
    if (!check.loaded || !check.result.ok()) return;
    const jm::JsonValue* findings = array_of(check.result.json, "findings");
    if (findings == nullptr || findings->a->empty()) b.label("検査: 所見はありません", &b.theme().ok);
    else render_findings(b, findings, "検査の所見");
}

void SituationView::render_findings(ui::ViewBuilder& b, const Json* findings, const std::string& title) {
    if (findings == nullptr || !findings->is_array() || findings->a->empty()) return;
    b.label(title, &b.theme().warn);
    for (const jm::JsonValue& finding : *findings->a) {
        const bool        error = text_of(finding, "severity") == "error";
        const std::string where = text_of(finding, "situation").empty() ? text_of(finding, "path")
                                                                         : text_of(finding, "situation") + " " + text_of(finding, "path");
        b.label(text_of(finding, "code") + "  " + where + ": " + text_of(finding, "message"),
                error ? &b.theme().error : &b.theme().warn);
    }
}

void SituationView::render_detail(ui::ViewBuilder& b, const Json& set) {
    const Json& answer = slot("situation").result.json;
    b.separator();
    b.label("詳細: " + selected_);
    render_findings(b, answer.find("findings"), "この定義の所見");
    {
        ui::ViewBuilder head = b.row(6);
        head.text_field(fields_.title, "名前", 240);
        head.text_field(fields_.layer, "レイヤー", 140);
        head.text_field(fields_.priority, "優先度", 80);
    }
    b.text_field(fields_.summary, "説明 (describe.summary)", 640);
    b.text_field(fields_.tags, "タグ (, 区切り)", 640);
    render_condition(b);
    render_values(b, set);
    {
        ui::ViewBuilder actions = b.row(6);
        const jm::JsonValue set_copy = set;
        actions.button("検査して保存", [this, set_copy] { save_fields(set_copy); }, true, true);
        const std::string id = selected_;
        actions.button("この定義を消す", [this, id] { remove(id); }, false, true);
        const std::string layer = fields_.layer;
        live_button(actions, "ピン留め", "pin", [this, id, layer] {
            Json body = Json::make_object();
            body.set("layer", str(layer));
            body.set("id", str(id));
            send_live("pin", body, "ピン留めしました: " + id);
        });
        live_button(actions, "ピン留めを外す", "unpin", [this, layer] {
            Json body = Json::make_object();
            body.set("layer", str(layer));
            send_live("unpin", body, "ピン留めを外しました");
        });
    }
    const Slot& saved = slot("save");
    if (saved.loaded && !saved.result.ok()) render_findings(b, saved.result.json.find("findings"), "保存を止めた誤り (ファイルは書いていません)");
    render_tried(b, set);
}

void SituationView::render_condition(ui::ViewBuilder& b) {
    b.label("条件 (when)。空にすると条件なし");
    b.text_area(fields_.when, 640, 5);
    Json when;
    if (!fields_.when.empty() && jm::parse(fields_.when, when) && when.is_object()) {
        ui::ViewBuilder tree = b.panel(1);
        for (const std::string& line : model::condition_lines(when)) tree.label(line, &b.theme().muted);
    }
    const jm::JsonValue* game  = current_game();
    const jm::JsonValue* state = game != nullptr ? game->find("state") : nullptr;
    const jm::JsonValue* rows  = state != nullptr && state->is_object() ? array_of(*state, "definitions") : nullptr;
    if (rows == nullptr) return;
    for (const jm::JsonValue& row : *rows->a) {
        if (text_of(row, "id") != selected_) continue;
        std::string line = "今のゲームでの条件: " + scalar_text(*row.find("when"));
        if (const jm::JsonValue* missing = array_of(row, "missing"); missing != nullptr && !missing->a->empty()) {
            line += " / 足りない事実: " + jm::serialize(*missing);
        }
        b.label(line);
    }
}

void SituationView::render_values(ui::ViewBuilder& b, const Json& set) {
    const jm::JsonValue* keys = array_of(set, "keys");
    if (keys == nullptr || keys->a->empty()) {
        b.muted("キーがありません (keys.json)");
        return;
    }
    b.label("キーごとの値。左 = 定義に保存する値 (空 = 書かない)、右 = ゲームで試す値");
    ui::ViewBuilder grid = b.panel(2);
    std::string     channel;
    for (const jm::JsonValue& key : *keys->a) {
        const std::string name = text_of(key, "key");
        if (text_of(key, "channel") != channel) {
            channel = text_of(key, "channel");
            grid.label(channel, &b.theme().muted);
        }
        ui::ViewBuilder r = grid.row(6);
        r.clipped_label(key_label(key), 360);
        r.text_field(fields_.values[name], "保存する値", 140);
        r.text_field(tried_[name], "試す値", 140);
    }
    ui::ViewBuilder actions = b.row(6);
    const jm::JsonValue keys_copy = *keys;
    live_button(actions, "試す (ゲームへ送るだけ)", "preview", [this, keys_copy] { send_try(keys_copy); });
    live_button(actions, "試しをやめる", "preview_clear", [this] {
        send_live("preview_clear", Json::make_object(), "試しをやめました", [this] {
            for (auto& [key, text] : tried_) text.clear();   // the fields keep their strings; only the texts go
            try_.clear();
            chosen_.clear();
        });
    });
}

void SituationView::send_try(const Json& keys) {
    Json                               values = Json::make_object();
    std::map<std::string, std::string> sent;
    for (const jm::JsonValue& key : *keys.a) {
        const auto text = tried_.find(text_of(key, "key"));
        if (text == tried_.end() || text->second.empty()) continue;
        const auto value = model::typed_value(text_of(key, "type"), text->second);
        if (!value) {
            set_notice(text->first + ": 値が型 (" + text_of(key, "type") + ") に合いません", false);
            return;
        }
        values.set(text->first, *value);
        sent[text->first] = text->second;
    }
    if (sent.empty()) {
        set_notice("試す値を入れてください", false);
        return;
    }
    Json body = Json::make_object();
    body.set("values", values);
    const uint64_t conn = model::connection_of(slot("live").result.json, app_);
    send_live("preview", body, "試しの値を送りました (ファイルは書いていません)", [this, conn, sent] { try_.took(conn, sent); });
}

void SituationView::render_tried(ui::ViewBuilder& b, const Json& set) {
    const jm::JsonValue* definition = slot("situation").result.json.find("definition");
    if (definition == nullptr) return;
    // Only what the game took: a text that was typed but never sent was not tried.
    const std::vector<model::TriedValue> differences = model::tried_differences(*definition, try_.values);
    if (differences.empty()) return;
    b.label("ゲームで試している値と保存してある値の違い (書くキーを選ぶ)");
    ui::ViewBuilder panel = b.panel(2);
    for (const model::TriedValue& d : differences) {
        const std::string key = d.key;
        panel.list_item(d.key + ": " + (d.saved.empty() ? "(なし)" : d.saved) + " → " + d.tried, chosen_.count(key) > 0, [this, key] {
            if (chosen_.erase(key) == 0) chosen_.insert(key);
            touch();
        });
    }
    const jm::JsonValue set_copy = set;
    b.button("この値を定義に書く", [this, set_copy] { write_tried(set_copy); }, false, true);
}

void SituationView::create(const Json& set) {
    if (new_id_.empty()) {
        set_notice("新しい id を入れてください", false);
        return;
    }
    std::string layer = layer_filter_;
    if (const jm::JsonValue* layers = array_of(set, "layers"); layer.empty() && layers != nullptr && !layers->a->empty()) {
        layer = text_of(layers->a->front(), "id");
    }
    Json definition = Json::make_object();
    definition.set("id", str(new_id_));
    definition.set("title", str(new_id_));
    definition.set("layer", str(layer));
    definition.set("priority", jm::JsonValue::make_number(0));
    Json body = Json::make_object();
    body.set("definition", definition);
    body.set("create", jm::JsonValue::make_bool(true));
    const std::string id = new_id_;
    fetch("save", "POST", "/api/situation", jm::serialize(body), [this, id](const ApiResult& r) {
        set_notice(r.ok() ? "作りました: " + id : r.error_text(), r.ok());
        if (!r.ok()) return;
        new_id_.clear();
        get("set", "/api/set");
        open(id);
    });
}

void SituationView::save(const Json& definition) {
    Json body = Json::make_object();
    body.set("definition", definition);
    fetch("save", "POST", "/api/situation", jm::serialize(body), [this](const ApiResult& r) {
        set_notice(r.ok() ? "保存しました: " + text_of(r.json, "file") : r.error_text(), r.ok());
        if (!r.ok()) return;
        get("set", "/api/set");
        reload_selected();   // a save does not end a try
    });
}

void SituationView::save_fields(const Json& set) {
    const jm::JsonValue* definition = slot("situation").result.json.find("definition");
    const jm::JsonValue* keys       = set.find("keys");
    std::string          err;
    const auto edited = model::edited_definition(definition != nullptr ? *definition : Json::make_object(),
                                                 keys != nullptr ? *keys : Json::make_array(), fields_, err);
    if (!edited) {
        set_notice(err, false);
        return;
    }
    save(*edited);
}

void SituationView::write_tried(const Json& set) {
    const jm::JsonValue* definition = slot("situation").result.json.find("definition");
    const jm::JsonValue* keys       = set.find("keys");
    if (definition == nullptr || keys == nullptr || chosen_.empty()) {
        set_notice("書くキーを選んでください", false);
        return;
    }
    std::string err;
    const auto  edited = model::with_tried_values(*definition, *keys, try_.values, chosen_, err);
    if (!edited) {
        set_notice(err, false);
        return;
    }
    save(*edited);
}

void SituationView::remove(const std::string& id) {
    Json body = Json::make_object();
    body.set("id", str(id));
    fetch("delete", "POST", "/api/situation/delete", jm::serialize(body), [this, id](const ApiResult& r) {
        set_notice(r.ok() ? "消しました: " + id : r.error_text(), r.ok());
        if (!r.ok()) return;
        selected_.clear();
        get("set", "/api/set");
    });
}

} // namespace ergo::studio::views
