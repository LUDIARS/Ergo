#include "tables_view.h"

#include "json_render.h"

#include <cstdio>
#include <cstdlib>

namespace ergo::studio::views {
namespace jm = ergo::common::jsonm;

namespace {

jm::JsonValue str(const std::string& s) { return jm::JsonValue::make_string(s); }

std::string range_text(const jm::JsonValue& column) {
    const jm::JsonValue* lo = column.find("min");
    const jm::JsonValue* hi = column.find("max");
    std::string out;
    if (lo != nullptr && lo->is_number()) out += cell_text(*lo);
    if ((lo != nullptr && lo->is_number()) || (hi != nullptr && hi->is_number())) out += "..";
    if (hi != nullptr && hi->is_number()) out += cell_text(*hi);
    return out;
}

} // namespace

jm::JsonValue cell_value(const std::string& type, const std::string& text) {
    if (text.empty()) return jm::JsonValue::make_null();
    if (type == "number" || type == "integer") {
        char* end = nullptr;
        const double v = std::strtod(text.c_str(), &end);
        if (end != nullptr && *end == '\0') return jm::JsonValue::make_number(v);
        return str(text);
    }
    if (type == "boolean") {
        if (text == "true") return jm::JsonValue::make_bool(true);
        if (text == "false") return jm::JsonValue::make_bool(false);
        return str(text);
    }
    return str(text);
}

std::string cell_text(const jm::JsonValue& v) {
    if (v.is_null()) return {};
    if (v.is_string()) return v.s;
    if (v.is_bool()) return v.b ? "true" : "false";
    if (v.is_number()) {
        char buf[48];
        std::snprintf(buf, sizeof(buf), "%.10g", v.n);
        return buf;
    }
    return jm::serialize(v);
}

TablesView::TablesView(host::IPlugin& plugin) : ApiView(plugin) {}

void TablesView::on_first_show() {
    get("tables", "/api/tables");
    if (!table_.empty()) open(table_);
}

void TablesView::open(const std::string& id) {
    table_ = id;
    compared_.clear();
    fetch("table", "GET", "/api/table?id=" + url_encode(id), {}, [this](const ApiResult& r) {
        if (r.ok()) fresh_rows_ = true;
    });
    get("versions", "/api/versions?id=" + url_encode(id));
    get("live", "/api/live?id=" + url_encode(id));
    touch();
}

void TablesView::take_loaded_rows() {
    if (!fresh_rows_) return;
    fresh_rows_ = false;
    const auto& answer = slot("table").result.json;
    columns_.clear();
    rows_.clear();
    const jm::JsonValue* schema = answer.find("schema");
    if (schema == nullptr) return;
    columns_.push_back(text_of(*schema, "key"));
    if (const jm::JsonValue* cols = schema->find("columns"); cols != nullptr && cols->is_array())
        for (const auto& c : *cols->a) columns_.push_back(text_of(c, "name"));
    if (const jm::JsonValue* rows = answer.find("rows"); rows != nullptr && rows->is_array()) {
        for (const auto& r : *rows->a) {
            std::map<std::string, std::string> cells;
            for (const auto& c : columns_)
                if (const jm::JsonValue* v = r.find(c)) cells[c] = cell_text(*v);
            rows_.push_back(std::move(cells));
        }
    }
}

void TablesView::render(ui::ViewBuilder& b) {
    b.title(plugin_.info().title);
    b.muted(plugin_.info().description);
    render_notice(b);
    if (!slot_state(b, "tables")) return;
    const auto& list = slot("tables").result.json;
    if (const jm::JsonValue* errs = list.find("schema_errors"); errs != nullptr && errs->is_array())
        for (const auto& e : *errs->a) b.label("形の宣言の誤り: " + e.as_string(), &b.theme().error);
    const jm::JsonValue* tables = list.find("tables");
    if (tables == nullptr || !tables->is_array() || tables->a->empty()) {
        b.muted("使っているプラグインにデータテーブルがありません");
        return;
    }
    {
        ui::ViewBuilder panel = b.panel(2);
        for (const auto& t : *tables->a) {
            const std::string id = text_of(t, "id");
            const double bad = t.find("errors") ? t.find("errors")->as_number() : 0;
            std::string detail = text_of(t, "plugin") + " / " + cell_text(*t.find("rows")) + " 行";
            if (bad > 0) detail += " / 合わない行 " + cell_text(*t.find("errors"));
            panel.list_item(text_of(t, "title") + "  (" + id + ")", id == table_, [this, id] { open(id); }, detail);
        }
    }
    if (table_.empty()) return;
    take_loaded_rows();
    if (!slot_state(b, "table")) return;
    const auto& answer = slot("table").result.json;
    const jm::JsonValue* schema = answer.find("schema");
    if (schema == nullptr) return;
    b.label(text_of(*schema, "title"));
    if (!text_of(*schema, "description").empty()) b.muted(text_of(*schema, "description"));
    b.muted("ファイル: " + text_of(answer, "file"));
    render_errors(b, answer.find("errors"), "ファイルの中で形に合わない行 (読み込んでいません)");
    render_grid(b, *schema);
    {
        ui::ViewBuilder r = b.row(6);
        r.text_field(name_, "版の名前", 200);
        r.text_field(note_, "メモ", 320);
        const jm::JsonValue schema_copy = *schema;
        r.button("確かめて保存", [this, schema_copy] { save(schema_copy); }, true, true);
    }
    const Slot& saved = slot("save");
    if (saved.loaded && !saved.result.ok()) render_errors(b, saved.result.json.find("errors"), "保存できなかった行");
    render_live(b);
    render_versions(b);
}

void TablesView::render_grid(ui::ViewBuilder& b, const jm::JsonValue& schema) {
    std::map<std::string, const jm::JsonValue*> by_name;
    if (const jm::JsonValue* cols = schema.find("columns"); cols != nullptr && cols->is_array())
        for (const auto& c : *cols->a) by_name[text_of(c, "name")] = &c;
    constexpr float kCell = 120;
    ui::ViewBuilder grid = b.panel(2);
    {
        ui::ViewBuilder head = grid.row(4);
        for (const auto& c : columns_) {
            std::string label = c;
            if (const auto it = by_name.find(c); it != by_name.end()) {
                const std::string unit = text_of(*it->second, "unit"), range = range_text(*it->second);
                if (!unit.empty()) label += " [" + unit + "]";
                if (!range.empty()) label += " " + range;
            }
            head.clipped_label(label, kCell, &b.theme().muted);
        }
    }
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        ui::ViewBuilder r = grid.row(4);
        for (const auto& c : columns_) r.text_field(rows_[i][c], c, kCell);
        r.button("削除", [this, i] {
            if (i < rows_.size()) rows_.erase(rows_.begin() + static_cast<std::ptrdiff_t>(i));
            touch();
        });
    }
    grid.button("行を足す", [this] {
        rows_.emplace_back();
        touch();
    });
}

void TablesView::render_errors(ui::ViewBuilder& b, const jm::JsonValue* errors, const std::string& title) {
    if (errors == nullptr || !errors->is_array() || errors->a->empty()) return;
    b.label(title, &b.theme().warn);
    for (const auto& e : *errors->a) {
        std::string where = "行 " + cell_text(*e.find("line"));
        if (!text_of(e, "key").empty()) where += " (" + text_of(e, "key") + ")";
        if (!text_of(e, "column").empty()) where += " " + text_of(e, "column");
        b.label(where + ": " + text_of(e, "why"), &b.theme().warn);
    }
}

void TablesView::save(const jm::JsonValue& schema) {
    std::map<std::string, std::string> types;
    types[text_of(schema, "key")] = "text";
    if (const jm::JsonValue* cols = schema.find("columns"); cols != nullptr && cols->is_array())
        for (const auto& c : *cols->a) types[text_of(c, "name")] = text_of(c, "type");
    jm::JsonValue rows = jm::JsonValue::make_array();
    for (const auto& r : rows_) {
        jm::JsonValue row = jm::JsonValue::make_object();
        for (const auto& [col, text] : r) {
            jm::JsonValue v = cell_value(types[col], text);
            if (!v.is_null()) row.set(col, v);
        }
        rows.push(std::move(row));
    }
    jm::JsonValue body = jm::JsonValue::make_object();
    body.set("id", str(table_));
    body.set("name", str(name_));
    body.set("note", str(note_));
    body.set("rows", rows);
    const std::string id = table_;
    fetch("save", "POST", "/api/table", jm::serialize(body), [this, id](const ApiResult& r) {
        set_notice(r.ok() ? "保存しました: " + text_of(r.json, "version") : r.error_text(), r.ok());
        if (!r.ok()) return;
        name_.clear();
        note_.clear();
        fetch("table", "GET", "/api/table?id=" + url_encode(id), {}, [this](const ApiResult& t) {
            if (t.ok()) fresh_rows_ = true;
        });
        get("versions", "/api/versions?id=" + url_encode(id));
        get("live", "/api/live?id=" + url_encode(id));
    });
}

void TablesView::render_live(ui::ViewBuilder& b) {
    const Slot& s = slot("live");
    if (!s.loaded || !s.result.ok()) return;
    const jm::JsonValue* cells = s.result.json.find("cells");
    if (cells == nullptr || !cells->is_array() || cells->a->empty()) return;
    std::size_t bound = 0, differs = 0;
    for (const auto& c : *cells->a) {
        if (c.find("live")->is_null()) continue;
        ++bound;
        if (!c.find("same")->as_bool()) ++differs;
    }
    ui::ViewBuilder r = b.row(6);
    r.label("動いているアプリとの比較: " + std::to_string(bound) + " 項目がつながっていて、" + std::to_string(differs) +
            " 項目が違います");
    const std::string id = table_;
    r.button("比べ直す", [this, id] { get("live", "/api/live?id=" + url_encode(id)); });
    for (const auto& c : *cells->a) {
        if (c.find("live")->is_null() || c.find("same")->as_bool()) continue;
        b.label(text_of(c, "key") + " / " + text_of(c, "column") + ": 表 " + cell_text(*c.find("table")) + "  アプリ " +
                    cell_text(*c.find("live")) + "  (" + text_of(c, "variable") + ")",
                &b.theme().warn);
    }
}

void TablesView::render_versions(ui::ViewBuilder& b) {
    b.label("版");
    if (!slot_state(b, "versions")) return;
    const jm::JsonValue* list = slot("versions").result.json.find("versions");
    if (list == nullptr || !list->is_array() || list->a->empty()) {
        b.muted("まだ版がありません (保存するたびに版ができます)");
        return;
    }
    const std::string table = table_;
    ui::ViewBuilder panel = b.panel(3);
    for (const auto& v : *list->a) {
        const std::string id = text_of(v, "id");
        ui::ViewBuilder r = panel.row(8);
        r.clipped_label(text_of(v, "name") + "  " + text_of(v, "created") + "  " + cell_text(*v.find("rows")) + " 行", 360);
        r.clipped_label(text_of(v, "note"), 240, &b.theme().muted);
        r.button("差分", [this, id, table] {
            compared_ = id;
            get("version", "/api/version?id=" + url_encode(table) + "&version=" + url_encode(id));
        }, id == compared_);
        r.button("戻す", [this, id, table] {
            jm::JsonValue body = jm::JsonValue::make_object();
            body.set("id", str(table));
            body.set("version", str(id));
            fetch("restore", "POST", "/api/restore", jm::serialize(body), [this, id, table](const ApiResult& r) {
                set_notice(r.ok() ? id + " の行を新しい版として戻しました" : r.error_text(), r.ok());
                if (r.ok()) open(table);
            });
        }, false, true);
    }
    if (compared_.empty()) return;
    const Slot& s = slot("version");
    if (!s.loaded || !s.result.ok()) return;
    const jm::JsonValue* diff = s.result.json.find("diff");
    b.label(compared_ + " と今のファイルの違い (今 → その版)");
    if (diff == nullptr || !diff->is_array() || diff->a->empty()) {
        b.muted("違いはありません");
        return;
    }
    for (const auto& d : *diff->a) {
        const std::string column = text_of(d, "column");
        if (column.empty()) {
            b.label(text_of(d, "key") + (d.find("before")->is_null() ? ": その版にだけある行" : ": その版に無い行"));
            continue;
        }
        b.label(text_of(d, "key") + " / " + column + ": " + cell_text(*d.find("before")) + " → " +
                cell_text(*d.find("after")));
    }
}

} // namespace ergo::studio::views
