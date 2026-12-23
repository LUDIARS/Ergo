#include "situation_view_model.h"

#include <cstdio>
#include <cstdlib>

namespace ergo::studio::views::situation_model {
namespace jm = ergo::common::jsonm;

namespace {

JsonValue str(const std::string& s) { return JsonValue::make_string(s); }

std::string text_member(const JsonValue& object, const char* key) {
    const JsonValue* v = object.find(key);
    return v != nullptr ? v->as_string() : std::string();
}

std::string number_text(double v) {
    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.10g", v);
    return buf;
}

std::string trimmed(const std::string& text) {
    const auto b = text.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return text.substr(b, text.find_last_not_of(" \t\r\n") - b + 1);
}

/// A copy that shares nothing with `value` (jsonm containers are shared pointers).
JsonValue clone(const JsonValue& value) {
    JsonValue out;
    jm::parse(jm::serialize(value), out);
    return out;
}

/// The object member `key` of `parent`, made when it is missing or not an object.
JsonValue& object_member(JsonValue& parent, const std::string& key) {
    if (parent.o->find(key) == parent.o->end() || !(*parent.o)[key].is_object()) parent.set(key, JsonValue::make_object());
    return (*parent.o)[key];
}

/// The saved value of `key` in `definition` (any channel), or null.
const JsonValue* saved_value(const JsonValue& definition, const std::string& key) {
    const JsonValue* channels = definition.find("channels");
    if (channels == nullptr || !channels->is_object()) return nullptr;
    for (const auto& [name, channel] : *channels->o) {
        const JsonValue* values = channel.find("values");
        if (values == nullptr || !values->is_object()) continue;
        if (const JsonValue* v = values->find(key)) return v;
    }
    return nullptr;
}

/// Write (or, for an empty text, remove) one key of a definition's channels.
bool put_value(JsonValue& definition, const JsonValue& key_def, const std::string& text, std::string& err) {
    const std::string key     = text_member(key_def, "key");
    const std::string channel = text_member(key_def, "channel");
    JsonValue&        values  = object_member(object_member(object_member(definition, "channels"), channel), "values");
    if (trimmed(text).empty()) {
        values.o->erase(key);
        return true;
    }
    const auto value = typed_value(text_member(key_def, "type"), trimmed(text));
    if (!value) {
        err = key + ": 値が型 (" + text_member(key_def, "type") + ") に合いません";
        return false;
    }
    values.set(key, *value);
    return true;
}

bool put_describe(JsonValue& definition, const DefinitionFields& fields) {
    JsonValue& describe = object_member(definition, "describe");
    describe.set("summary", str(fields.summary));
    JsonValue   tags = JsonValue::make_array();
    std::size_t start = 0;
    while (start <= fields.tags.size()) {
        const std::size_t end = fields.tags.find(',', start);
        const std::string tag = trimmed(fields.tags.substr(start, end == std::string::npos ? std::string::npos : end - start));
        if (!tag.empty()) tags.push(str(tag));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    describe.set("tags", std::move(tags));
    return true;
}

bool put_when(JsonValue& definition, const std::string& text, std::string& err) {
    if (trimmed(text).empty()) {
        definition.o->erase("when");
        return true;
    }
    JsonValue when;
    if (!jm::parse(text, when) || !when.is_object()) {
        err = "条件が JSON のオブジェクトとして読めません";
        return false;
    }
    definition.set("when", std::move(when));
    return true;
}

void condition_lines_into(const JsonValue& node, int depth, std::vector<std::string>& out) {
    const std::string pad(static_cast<std::size_t>(depth) * 2, ' ');
    if (!node.is_object() || depth > 8) {
        out.push_back(pad + "?");
        return;
    }
    for (const char* group : {"all", "any"}) {
        const JsonValue* children = node.find(group);
        if (children == nullptr || !children->is_array()) continue;
        out.push_back(pad + (std::string(group) == "all" ? "all (すべて)" : "any (どれか)"));
        for (const JsonValue& child : *children->a) condition_lines_into(child, depth + 1, out);
        return;
    }
    if (const JsonValue* inner = node.find("not")) {
        out.push_back(pad + "not (でない)");
        condition_lines_into(*inner, depth + 1, out);
        return;
    }
    const JsonValue* value = node.find("value");
    std::string      line  = pad + text_member(node, "fact") + " " + text_member(node, "op");
    if (value != nullptr) line += " " + (value->is_array() || value->is_object() ? jm::serialize(*value) : value_text(*value));
    out.push_back(line);
}

} // namespace

const JsonValue* find_game(const JsonValue& live, const std::string& app) {
    const JsonValue* games = live.find("games");
    if (games == nullptr || !games->is_array()) return nullptr;
    for (const JsonValue& game : *games->a) {
        if (app.empty() || text_member(game, "app") == app) return &game;
    }
    return nullptr;
}

std::string blocked_reason(const JsonValue& live, const std::string& app, const std::string& op) {
    const JsonValue* game = find_game(live, app);
    if (game == nullptr) return "ゲームがつながっていません";
    const JsonValue* requires_cap = live.find("requires");
    const std::string cap = requires_cap != nullptr ? text_member(*requires_cap, op.c_str()) : std::string();
    if (cap.empty()) return "この操作はありません";
    const JsonValue* caps = game->find("caps");
    if (caps != nullptr && caps->is_array()) {
        for (const JsonValue& have : *caps->a) {
            if (have.as_string() == cap) return {};
        }
    }
    return "つながっているゲームが対応していません (" + cap + ")";
}

uint64_t connection_of(const JsonValue& live, const std::string& app) {
    const JsonValue* game = find_game(live, app);
    const JsonValue* conn = game != nullptr ? game->find("conn") : nullptr;
    return conn != nullptr && conn->as_number() > 0.0 ? static_cast<uint64_t>(conn->as_number()) : 0;
}

std::string stale_set_line(const JsonValue& set, const JsonValue& live, const std::string& app) {
    const JsonValue* game = find_game(live, app);
    if (game == nullptr) return {};
    const std::string running = text_member(*game, "set_hash");
    const std::string saved   = text_member(set, "set_hash");
    if (running.empty() || saved.empty() || running == saved) return {};
    return "ゲーム (" + text_member(*game, "app") + ") は、保存してある定義と違う版で動いています (ゲーム " + running +
           " / 保存 " + saved + ")。保存した値をゲームで見るには「定義を読み直す」を押してください";
}

void Try::took(uint64_t on_conn, const std::map<std::string, std::string>& sent) {
    if (on_conn != conn) values.clear();
    conn = on_conn;
    if (conn == 0) return;   // no game to hold them
    for (const auto& [key, text] : sent) values[key] = text;
}

bool Try::end_unless(uint64_t conn_now) {
    if (conn == 0 || conn == conn_now) return false;
    clear();
    return true;
}

void Try::clear() {
    conn = 0;
    values.clear();
}

std::string value_text(const JsonValue& value) {
    if (value.is_string()) return value.s;
    if (value.is_bool()) return value.b ? "true" : "false";
    if (value.is_number()) return number_text(value.n);
    return {};
}

std::optional<JsonValue> typed_value(const std::string& type, const std::string& text) {
    if (type == "string") return str(text);
    if (type == "bool") {
        if (text == "true") return JsonValue::make_bool(true);
        if (text == "false") return JsonValue::make_bool(false);
        return std::nullopt;
    }
    char*        end = nullptr;
    const double v   = std::strtod(text.c_str(), &end);
    if (text.empty() || end == nullptr || *end != '\0') return std::nullopt;
    return JsonValue::make_number(v);
}

DefinitionFields fields_of(const JsonValue& definition) {
    DefinitionFields out;
    out.title = text_member(definition, "title");
    out.layer = text_member(definition, "layer");
    if (const JsonValue* priority = definition.find("priority")) out.priority = value_text(*priority);
    if (const JsonValue* describe = definition.find("describe"); describe != nullptr && describe->is_object()) {
        out.summary = text_member(*describe, "summary");
        if (const JsonValue* tags = describe->find("tags"); tags != nullptr && tags->is_array()) {
            for (const JsonValue& tag : *tags->a) out.tags += (out.tags.empty() ? "" : ", ") + tag.as_string();
        }
    }
    if (const JsonValue* when = definition.find("when")) out.when = jm::serialize(*when);
    const JsonValue* channels = definition.find("channels");
    if (channels == nullptr || !channels->is_object()) return out;
    for (const auto& [name, channel] : *channels->o) {
        const JsonValue* values = channel.find("values");
        if (values == nullptr || !values->is_object()) continue;
        for (const auto& [key, value] : *values->o) out.values[key] = value_text(value);
    }
    return out;
}

std::optional<JsonValue> edited_definition(const JsonValue& base, const JsonValue& keys, const DefinitionFields& fields,
                                           std::string& err) {
    JsonValue out = base.is_object() ? clone(base) : JsonValue::make_object();
    out.set("title", str(fields.title));
    out.set("layer", str(trimmed(fields.layer)));
    const auto priority = typed_value("number", trimmed(fields.priority.empty() ? "0" : fields.priority));
    if (!priority) {
        err = "優先度は数で入れてください";
        return std::nullopt;
    }
    out.set("priority", *priority);
    put_describe(out, fields);
    if (!put_when(out, fields.when, err)) return std::nullopt;
    if (keys.is_array()) {
        for (const JsonValue& key_def : *keys.a) {
            const auto text = fields.values.find(text_member(key_def, "key"));
            if (!put_value(out, key_def, text == fields.values.end() ? std::string() : text->second, err)) return std::nullopt;
        }
    }
    return out;
}

std::vector<TriedValue> tried_differences(const JsonValue& definition, const std::map<std::string, std::string>& tried) {
    std::vector<TriedValue> out;
    for (const auto& [key, text] : tried) {
        const JsonValue*  saved      = saved_value(definition, key);
        const std::string saved_text = saved != nullptr ? value_text(*saved) : std::string();
        if (saved_text != trimmed(text)) out.push_back({key, saved_text, trimmed(text)});
    }
    return out;
}

std::optional<JsonValue> with_tried_values(const JsonValue& base, const JsonValue& keys,
                                           const std::map<std::string, std::string>& tried,
                                           const std::set<std::string>& chosen, std::string& err) {
    JsonValue out = base.is_object() ? clone(base) : JsonValue::make_object();
    if (!keys.is_array()) return out;
    for (const JsonValue& key_def : *keys.a) {
        const std::string key  = text_member(key_def, "key");
        const auto        text = tried.find(key);
        if (chosen.count(key) == 0 || text == tried.end()) continue;
        if (!put_value(out, key_def, text->second, err)) return std::nullopt;
    }
    return out;
}

std::vector<std::string> condition_lines(const JsonValue& when) {
    std::vector<std::string> out;
    condition_lines_into(when, 0, out);
    return out;
}

std::string report_line(const JsonValue& report_frame) {
    const JsonValue* report = report_frame.find("report");
    if (report == nullptr || !report->is_object()) return text_member(report_frame, "phase");
    auto number = [report](const char* key) {
        const JsonValue* v = report->find(key);
        return number_text(v != nullptr ? v->as_number() : 0.0);
    };
    const JsonValue* cleared  = report->find("cleared");
    const JsonValue* failures = report->find("failures");
    std::string line = (cleared != nullptr && cleared->as_bool()) ? "(解いた)" : text_member(*report, "recipe");
    line += "  " + text_member(report_frame, "phase") + "  手順 " + number("steps") + " / 省いた " + number("skipped") +
            " / 読んだファイル " + number("files_read") + " / 準備 " + number("prepare_ms") + " ms / 適用 " +
            number("apply_ms") + " ms";
    if (failures != nullptr && failures->is_array() && !failures->a->empty()) {
        line += " / 失敗 " + std::to_string(failures->a->size());
    }
    return line;
}

} // namespace ergo::studio::views::situation_model
