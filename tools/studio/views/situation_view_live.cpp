// The situation tab's sections that work with the running game and with the folders around a
// definition: stage recipes, assets, and the live state. See situation_view.h.
#include "situation_view.h"

#include "json_render.h"
#include "plugins/common/json_pretty.h"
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

std::string pretty(const jm::JsonValue& value) { return plugins::OrderedJson::from(value).pretty(); }

/// The text of a fact as a JSON value: true / false, a number, otherwise the text itself.
jm::JsonValue fact_value(const std::string& text) {
    if (const auto flag = model::typed_value("bool", text)) return *flag;
    if (const auto number = model::typed_value("number", text)) return *number;
    return str(text);
}

/// "前回 → 今回" of the two newest reports when they are of the same recipe ("" otherwise).
std::string comparison_line(const jm::JsonValue& older, const jm::JsonValue& newer) {
    const jm::JsonValue* a = older.find("report");
    const jm::JsonValue* b = newer.find("report");
    if (a == nullptr || b == nullptr || text_of(*a, "recipe").empty() || text_of(*a, "recipe") != text_of(*b, "recipe")) return {};
    auto pair = [a, b](const char* key) {
        const jm::JsonValue* x = a->find(key);
        const jm::JsonValue* y = b->find(key);
        return (x != nullptr ? model::value_text(*x) : "0") + " → " + (y != nullptr ? model::value_text(*y) : "0");
    };
    return "1 回目と 2 回目: 読んだファイル " + pair("files_read") + " / 省いた手順 " + pair("skipped") + " / 準備 ms " +
           pair("prepare_ms");
}

} // namespace

const SituationView::Json* SituationView::current_game() const {
    const Slot& live = slot("live");
    return live.loaded && live.result.ok() ? model::find_game(live.result.json, app_) : nullptr;
}

void SituationView::refresh_live() {
    const uint64_t now = live_source_ != nullptr ? live_source_->live_revision() : 0;
    if (now == seen_live_) return;
    seen_live_ = now;
    get("live", "/api/live");
}

void SituationView::live_button(ui::ViewBuilder& b, const std::string& text, const std::string& op, ui::ClickFn on_click) {
    const Slot&       live   = slot("live");
    const std::string reason = live.loaded && live.result.ok() ? model::blocked_reason(live.result.json, app_, op)
                                                               : std::string("ゲームがつながっていません");
    if (reason.empty()) b.button(text, std::move(on_click));
    else b.muted(text + " (押せません: " + reason + ")");
}

void SituationView::send_live(const std::string& op, Json body, const std::string& done_text, std::function<void()> on_done) {
    if (!app_.empty()) body.set("app", str(app_));
    fetch("live_op", "POST", "/api/live/" + op, jm::serialize(body),
          [this, done_text, on_done = std::move(on_done)](const ApiResult& r) {
              set_notice(r.ok() ? done_text : r.error_text(), r.ok());
              if (r.ok() && on_done) on_done();
          });
}

void SituationView::reload_game() { send_live("reload", Json::make_object(), "ゲームが定義を読み直しました"); }

void SituationView::render_stages(ui::ViewBuilder& b) {
    b.separator();
    b.label("再現");
    const jm::JsonValue* stages = array_of(slot("situation").result.json, "stages");
    if (stages == nullptr || stages->a->empty()) b.muted("この定義の再現レシピはまだありません");
    else {
        ui::ViewBuilder panel = b.panel(2);
        for (const jm::JsonValue& stage : *stages->a) {
            const std::string id = text_of(stage, "id");
            ui::ViewBuilder   r  = panel.row(6);
            r.clipped_label(text_of(stage, "title").empty() ? id : text_of(stage, "title") + "  (" + id + ")", 320);
            live_button(r, "再現", "stage", [this, id] {
                Json body = Json::make_object();
                body.set("id", str(id));
                send_live("stage", body, "再現しました: " + id);
            });
            const jm::JsonValue recipe = stage.find("recipe") != nullptr ? *stage.find("recipe") : Json::make_object();
            r.button("編集", [this, recipe] { stage_text_ = pretty(recipe); touch(); });
            r.button("消す", [this, id] {
                Json body = Json::make_object();
                body.set("id", str(id));
                fetch("stage_delete", "POST", "/api/stage/delete", jm::serialize(body), [this, id](const ApiResult& res) {
                    set_notice(res.ok() ? "レシピを消しました: " + id : res.error_text(), res.ok());
                    if (res.ok()) reload_selected();
                });
            }, false, true);
        }
    }
    {
        ui::ViewBuilder actions = b.row(6);
        live_button(actions, "解く", "stage_clear", [this] { send_live("stage_clear", Json::make_object(), "再現を解きました"); });
        actions.text_field(capture_id_, "レシピの id (例: " + selected_ + "/now)", 240);
        live_button(actions, "今の状態をレシピにする", "capture", [this] {
            Json body = Json::make_object();
            body.set("id", str(capture_id_));
            body.set("situation", str(selected_));
            if (!app_.empty()) body.set("app", str(app_));
            fetch("capture", "POST", "/api/live/capture", jm::serialize(body), [this](const ApiResult& r) {
                const jm::JsonValue* recipe = r.json.find("recipe");
                if (r.ok() && recipe != nullptr) stage_text_ = pretty(*recipe);
                set_notice(r.ok() ? "今の状態が届きました。下の欄を確かめて「レシピを検査して保存」を押すとファイルになります" : r.error_text(), r.ok());
            });
        });
        actions.button("新しいレシピ", [this] {
            Json recipe = Json::make_object();
            recipe.set("schema", str("ergo-situation-stage-v1"));
            recipe.set("id", str(selected_ + "/new"));
            recipe.set("situation", str(selected_));
            recipe.set("title", str(""));
            recipe.set("scenes", Json::make_array());
            stage_text_ = pretty(recipe);
            touch();
        });
    }
    if (!stage_text_.empty()) {
        b.label("レシピの編集 (JSON)。保存するまでファイルは変わりません");
        b.text_area(stage_text_, 640, 10);
        ui::ViewBuilder actions = b.row(6);
        actions.button("レシピを検査して保存", [this] { save_stage_text(); }, true, true);
        actions.button("閉じる", [this] { stage_text_.clear(); touch(); });
    }
    const Slot& saved = slot("stage_save");
    if (saved.loaded && !saved.result.ok()) render_findings(b, saved.result.json.find("findings"), "レシピの保存を止めた誤り");
    render_reports(b);
}

void SituationView::save_stage_text() {
    Json recipe;
    if (!jm::parse(stage_text_, recipe) || !recipe.is_object()) {
        set_notice("レシピが JSON のオブジェクトとして読めません", false);
        return;
    }
    Json body = Json::make_object();
    body.set("recipe", recipe);
    fetch("stage_save", "POST", "/api/stage", jm::serialize(body), [this](const ApiResult& r) {
        set_notice(r.ok() ? "レシピを保存しました: " + text_of(r.json, "file") : r.error_text(), r.ok());
        if (!r.ok()) return;
        get("set", "/api/set");
        reload_selected();
    });
}

void SituationView::render_reports(ui::ViewBuilder& b) {
    const jm::JsonValue* game    = current_game();
    const jm::JsonValue* reports = game != nullptr ? array_of(*game, "reports") : nullptr;
    if (reports == nullptr || reports->a->empty()) return;
    b.label("再現の結果 (新しい順)");
    const auto& list = *reports->a;
    if (list.size() >= 2) {
        const std::string compared = comparison_line(list[list.size() - 2], list.back());
        if (!compared.empty()) b.label(compared);
    }
    ui::ViewBuilder panel = b.panel(1);
    std::size_t     shown = 0;
    for (auto it = list.rbegin(); it != list.rend() && shown < 6; ++it, ++shown) panel.label(model::report_line(*it), &b.theme().muted);
}

void SituationView::render_assets(ui::ViewBuilder& b) {
    b.separator();
    b.label("アセット");
    const jm::JsonValue* needs = array_of(slot("situation").result.json, "needs");
    if (needs == nullptr || needs->a->empty()) {
        b.muted("この定義が要るアセット (needs) はありません");
        return;
    }
    ui::ViewBuilder panel = b.panel(2);
    for (const jm::JsonValue& need : *needs->a) {
        const std::string asset = text_of(need, "asset"), kind = text_of(need, "kind"), state = text_of(need, "state");
        const std::string actual = text_of(need, "file").empty() ? text_of(need, "name") : text_of(need, "file");
        ui::ViewBuilder   r      = panel.row(6);
        r.clipped_label(asset + "  [" + kind + "]  " + state + (actual.empty() ? "" : "  → " + actual), 420,
                        state == "resolved" ? &b.theme().ok : &b.theme().warn);
        r.text_field(assign_text_[asset], "ファイル (アセットの置き場から) か名前", 260);
        r.button("ファイルを割り当て", [this, asset, kind] { assign(asset, kind); }, false, true);
        r.button("候補から選ぶ", [this, asset] { assign_target_ = asset; touch(); }, asset == assign_target_);
    }
    if (assign_target_.empty()) return;
    ui::ViewBuilder search = b.row(6);
    search.label(assign_target_ + " の候補:");
    search.text_field(file_query_, "ファイル名の一部", 240);
    search.button("候補を探す", [this] { get("files", "/api/files?kind=assets&q=" + url_encode(file_query_)); });
    const Slot& files = slot("files");
    if (!files.loaded) return;
    if (!files.result.ok()) {
        b.label(files.result.error_text(), &b.theme().error);
        return;
    }
    const jm::JsonValue* list = array_of(files.result.json, "files");
    if (list == nullptr || list->a->empty()) {
        b.muted("合うファイルがありません");
        return;
    }
    ui::ViewBuilder panel2 = b.panel(1);
    std::size_t     shown  = 0;
    for (const jm::JsonValue& file : *list->a) {
        if (++shown > 40) break;
        const std::string path = file.as_string();
        panel2.list_item(path, assign_text_[assign_target_] == path, [this, path] {
            assign_text_[assign_target_] = path;
            touch();
        });
    }
    if (list->a->size() > 40) b.muted("ほかにもあります。ファイル名の一部を入れて絞ってください");
}

void SituationView::assign(const std::string& asset, const std::string& kind) {
    const std::string text = assign_text_[asset];
    if (text.empty()) {
        set_notice("割り当てるファイルか名前を入れてください", false);
        return;
    }
    // A text with a '/' or a '.' is a file under the asset root; anything else is a name.
    const bool is_file = text.find('/') != std::string::npos || text.find('.') != std::string::npos;
    Json       body    = Json::make_object();
    body.set("asset", str(asset));
    body.set("kind", str(kind));
    body.set(is_file ? "file" : "name", str(text));
    fetch("assign", "POST", "/api/lock/assign", jm::serialize(body), [this, asset](const ApiResult& r) {
        set_notice(r.ok() ? "割り当てました: " + asset : r.error_text(), r.ok());
        if (!r.ok()) return;
        get("set", "/api/set");
        reload_selected();
    });
}

void SituationView::render_live(ui::ViewBuilder& b) {
    b.separator();
    b.label("ライブ");
    const Slot& live = slot("live");
    const jm::JsonValue* games = live.loaded && live.result.ok() ? array_of(live.result.json, "games") : nullptr;
    if (games == nullptr || games->a->empty()) {
        b.muted("ゲームがつながっていません (ゲーム側の ergo_situation_link が /situation/ws へつなぐと、ここに出ます)");
        return;
    }
    {
        ui::ViewBuilder panel = b.panel(2);
        for (const jm::JsonValue& game : *games->a) {
            const std::string app  = text_of(game, "app");
            const jm::JsonValue* caps = game.find("caps");
            panel.list_item(app, app == app_ || (app_.empty() && &game == &games->a->front()), [this, app] { app_ = app; touch(); },
                            "できること: " + (caps != nullptr ? jm::serialize(*caps) : std::string("[]")) + " / 定義の版 " + text_of(game, "set_hash"));
        }
    }
    const jm::JsonValue* game = current_game();
    if (game == nullptr) return;
    live_button(b, "定義を読み直す", "reload", [this] { reload_game(); });
    render_facts(b, *game);
}

void SituationView::render_facts(ui::ViewBuilder& b, const Json& game) {
    const jm::JsonValue* state = game.find("state");
    if (state == nullptr || !state->is_object()) {
        b.muted("ゲームからまだ状態が届いていません");
        return;
    }
    if (const jm::JsonValue* changed = array_of(*state, "changed"); changed != nullptr && !changed->a->empty()) {
        b.label("変わったキー: " + jm::serialize(*changed));
    }
    if (const jm::JsonValue* facts = array_of(*state, "facts")) {
        b.label("事実");
        ui::ViewBuilder panel = b.panel(1);
        for (const jm::JsonValue& fact : *facts->a) {
            const jm::JsonValue* value    = fact.find("value");
            const jm::JsonValue* flag     = fact.find("override");
            const bool           forced   = flag != nullptr && flag->as_bool();
            const std::string    name     = text_of(fact, "fact");
            panel.list_item(name + " = " + (value != nullptr ? scalar_text(*value) : std::string("(なし)")) + (forced ? "  [上書き中]" : ""),
                            name == fact_name_, [this, name] { fact_name_ = name; touch(); });
        }
        if (const jm::JsonValue* cut = state->find("truncated"); cut != nullptr && cut->as_bool()) b.muted("事実が多いため一部だけ届いています");
    }
    ui::ViewBuilder r = b.row(6);
    r.text_field(fact_name_, "事実の名前", 200);
    r.text_field(fact_value_, "上書きする値", 160);
    live_button(r, "上書き", "fact", [this] {
        Json facts = Json::make_object();
        facts.set(fact_name_, fact_value(fact_value_));
        Json body = Json::make_object();
        body.set("facts", facts);
        send_live("fact", body, "事実を上書きしました: " + fact_name_);
    });
    live_button(r, "解除", "fact", [this] {
        Json names = Json::make_array();
        names.push(str(fact_name_));
        Json body = Json::make_object();
        body.set("clear", names);
        send_live("fact", body, "上書きを解除しました: " + fact_name_);
    });
    live_button(r, "全部解除", "fact", [this] {
        Json body = Json::make_object();
        body.set("clear", Json::make_array());
        send_live("fact", body, "上書きを全部解除しました");
    });
}

} // namespace ergo::studio::views
