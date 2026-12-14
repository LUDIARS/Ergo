#include "render_pipeline_view.h"

#include <cmath>
#include <cstdlib>
#include <sstream>

namespace ergo::studio::views {

using ergo::common::jsonm::JsonValue;

namespace {

std::string text_of(const JsonValue& o, const char* key) {
    const JsonValue* v = o.find(key);
    return v != nullptr && v->is_string() ? v->s : std::string();
}

std::vector<std::string> strings_of(const JsonValue& o, const char* key) {
    std::vector<std::string> out;
    const JsonValue* v = o.find(key);
    if (v == nullptr || !v->is_array()) return out;
    for (const auto& s : *v->a)
        if (s.is_string()) out.push_back(s.s);
    return out;
}

std::string number_text(double v) {
    std::ostringstream out;
    out << v;
    return out.str();
}

bool number_of(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end == text.c_str() + text.size() && std::isfinite(out);
}

} // namespace

std::vector<PassRow> pass_rows(const JsonValue& profile, const JsonValue& timing) {
    std::vector<PassRow> rows;
    const JsonValue* passes = profile.find("render_passes");
    if (passes == nullptr || !passes->is_array()) return rows;
    for (const auto& p : *passes->a) {
        if (!p.is_object()) continue;
        PassRow r;
        r.name = text_of(p, "pass_name");
        const JsonValue* enabled = p.find("enabled");
        r.enabled = enabled == nullptr || !enabled->is_bool() || enabled->as_bool();
        r.outputs = strings_of(p, "render_targets");
        for (const auto& t : strings_of(p, "input_textures")) r.inputs.push_back(t);
        rows.push_back(std::move(r));
    }
    for (auto& r : rows) {
        for (auto& input : r.inputs) {
            std::string producer;
            for (const auto& other : rows) {
                if (&other == &r) continue;
                for (const auto& o : other.outputs)
                    if (o == input) producer = other.name;
            }
            input += producer.empty() ? "" : " ← " + producer;
        }
    }
    if (const JsonValue* t = timing.is_object() ? timing.find("passes") : nullptr; t != nullptr && t->is_array()) {
        for (const auto& e : *t->a) {
            const JsonValue* us = e.is_object() ? e.find("us") : nullptr;
            const std::string id = e.is_object() ? text_of(e, "id") : std::string();
            for (auto& r : rows)
                if (r.name == id && us != nullptr && us->is_number()) r.gpu_us = us->n;
        }
    }
    const JsonValue* editor = profile.find("_editor");
    const JsonValue* np = editor != nullptr ? editor->find("nodePositions") : nullptr;
    if (np != nullptr && np->is_object()) {
        for (auto& r : rows) {
            const JsonValue* pos = np->find(r.name);
            if (pos == nullptr || !pos->is_object()) continue;
            const JsonValue* x = pos->find("x");
            const JsonValue* y = pos->find("y");
            if (x != nullptr && x->is_number()) r.x = number_text(x->n);
            if (y != nullptr && y->is_number()) r.y = number_text(y->n);
        }
    }
    return rows;
}

bool with_positions(JsonValue& profile, const std::vector<PassRow>& rows, std::string& err) {
    JsonValue positions = JsonValue::make_object();
    for (const auto& r : rows) {
        if (r.x.empty() && r.y.empty()) continue;
        double x = 0, y = 0;
        if (!number_of(r.x, x) || !number_of(r.y, y)) {
            err = "「" + r.name + "」の位置は x と y の両方を数で入れてください";
            return false;
        }
        JsonValue pos = JsonValue::make_object();
        pos.set("x", JsonValue::make_number(x));
        pos.set("y", JsonValue::make_number(y));
        positions.set(r.name, std::move(pos));
    }
    JsonValue editor = JsonValue::make_object();
    editor.set("nodePositions", std::move(positions));
    profile.set("_editor", std::move(editor));
    return true;
}

void RenderPipelineView::open(const std::string& file) {
    ++local_revision_;
    file_ = file;
    const auto loaded = plugin_.store().load(file);
    if (!loaded.ok) {
        notice_ = loaded.err;
        notice_ok_ = false;
        profile_ = JsonValue();
        rows_.clear();
        return;
    }
    notice_.clear();
    profile_ = loaded.profile;
    rows_ = pass_rows(profile_, plugin_.last_timing());
}

void RenderPipelineView::build(ui::ViewBuilder& b) {
    b.title("描画パイプライン");
    if (!plugin_.store().configured()) {
        b.muted("ERGO_PICTOR_PROFILE_DIR が未設定なので、プロファイルを読めません。");
        return;
    }
    const auto list = plugin_.store().list();
    if (list.empty()) {
        b.muted("*.profile.json がありません: " + plugin_.store().dir().u8string());
        return;
    }
    {
        ui::ViewBuilder files = b.row(6);
        for (const auto& e : list) {
            files.list_item(e.profile_name, e.file == file_, [this, file = e.file] { open(file); }, e.file);
        }
    }
    if (!notice_.empty()) b.label(notice_, notice_ok_ ? &b.theme().ok : &b.theme().error);
    if (file_.empty()) {
        b.muted("プロファイルを選んでください");
        return;
    }
    // Timing arrives without a reopen: refresh it, keep the position fields as typed.
    const auto fresh = pass_rows(profile_, plugin_.last_timing());
    for (size_t i = 0; i < rows_.size() && i < fresh.size(); ++i) rows_[i].gpu_us = fresh[i].gpu_us;
    double slowest = 0;
    for (const auto& r : rows_) slowest = std::max(slowest, r.gpu_us);
    for (auto& r : rows_) {
        ui::ViewBuilder p = b.panel(3);
        {
            ui::ViewBuilder head = p.row(8);
            head.label(r.name.empty() ? "(名前なし)" : r.name, r.enabled ? nullptr : &b.theme().muted);
            if (!r.enabled) head.muted("無効");
            if (r.gpu_us >= 0) {
                const bool hot = slowest > 0 && r.gpu_us >= slowest;
                head.label(number_text(r.gpu_us) + " µs", hot ? &b.theme().warn : &b.theme().muted);
            }
        }
        for (const auto& in : r.inputs) p.muted("入力: " + in);
        for (const auto& out : r.outputs) p.muted("出力: " + out);
        ui::ViewBuilder pos = p.row(6);
        pos.label("位置");
        pos.text_field(r.x, "x", 80);
        pos.text_field(r.y, "y", 80);
    }
    b.name_next("save-positions");
    b.button("位置を保存", [this] {
        ++local_revision_;
        JsonValue profile = plugins::deep_copy(profile_);
        std::string err;
        if (!with_positions(profile, rows_, err)) {
            notice_ = err;
            notice_ok_ = false;
            return;
        }
        const auto saved = plugin_.save(profile, file_);
        notice_ok_ = saved.ok;
        notice_ = saved.ok ? "位置を保存しました" : saved.err;
        if (saved.ok) profile_ = saved.profile;
    }, true, true);
}

} // namespace ergo::studio::views
