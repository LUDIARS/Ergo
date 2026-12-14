#include "ergo/studio/host/data_table.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace ergo::studio::host {

namespace jsonm = ergo::common::jsonm;

namespace {

JsonValue str(const std::string& s) { return JsonValue::make_string(s); }

/// Table ids: [a-z0-9_.-]. Column names: [A-Za-z0-9_.] (they follow the data's own keys, "emission.maxAlive").
bool name_char(char c, bool table_id) {
    if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.') return true;
    return table_id ? c == '-' : (c >= 'A' && c <= 'Z');
}

bool valid_name(const std::string& n, bool table_id) {
    return !n.empty() && n.size() <= 64 && std::all_of(n.begin(), n.end(), [&](char c) { return name_char(c, table_id); });
}

std::string number_text(double v) {
    JsonValue n = JsonValue::make_number(v);
    return jsonm::serialize(n);
}

/// "" when `v` fits `c`.
std::string check_cell(const TableColumn& c, const JsonValue& v) {
    switch (c.type) {
    case ColumnType::number:
    case ColumnType::integer: {
        if (!v.is_number() || !std::isfinite(v.n)) return "must be a number";
        if (c.type == ColumnType::integer && std::floor(v.n) != v.n) return "must be a whole number";
        if (c.min && v.n < *c.min) return "below the minimum " + number_text(*c.min);
        if (c.max && v.n > *c.max) return "above the maximum " + number_text(*c.max);
        return {};
    }
    case ColumnType::text:
        return v.is_string() ? std::string() : "must be text";
    case ColumnType::boolean:
        return v.is_bool() ? std::string() : "must be true or false";
    case ColumnType::choice:
        if (!v.is_string()) return "must be one of the choices";
        return std::find(c.choices.begin(), c.choices.end(), v.s) != c.choices.end()
                   ? std::string()
                   : "\"" + v.s + "\" is not one of the choices";
    }
    return "unknown type";
}

bool same_value(const JsonValue& a, const JsonValue& b) {
    if (a.kind != b.kind) return false;
    switch (a.kind) {
    case jsonm::JsonKind::Null: return true;
    case jsonm::JsonKind::Bool: return a.b == b.b;
    case jsonm::JsonKind::Number: return a.n == b.n || std::fabs(a.n - b.n) <= 1e-9 * std::max(1.0, std::fabs(a.n));
    case jsonm::JsonKind::String: return a.s == b.s;
    default: return jsonm::serialize(a) == jsonm::serialize(b);
    }
}

const JsonValue* cell(const TableRow& row, const std::string& name) {
    const auto it = row.find(name);
    return it == row.end() ? nullptr : &it->second;
}

std::string key_of(const TableSchema& s, const TableRow& row) {
    const JsonValue* k = cell(row, s.key);
    return k != nullptr && k->is_string() ? k->s : std::string();
}

/// Checks the rows, refusing repeated keys after the first.
TableRows finish(const TableSchema& schema, std::vector<std::pair<std::size_t, TableRow>> candidates,
                 std::vector<CellError> errors) {
    TableRows out;
    out.errors = std::move(errors);
    std::set<std::string> keys;
    for (auto& [line, row] : candidates) {
        auto row_errors = check_row(schema, row);
        const std::string key = key_of(schema, row);
        if (row_errors.empty() && !keys.insert(key).second)
            row_errors.push_back({0, key, schema.key, "the key \"" + key + "\" is used by an earlier row"});
        for (auto& e : row_errors) {
            e.line = line;
            out.errors.push_back(std::move(e));
        }
        if (row_errors.empty()) out.rows.push_back(std::move(row));
    }
    return out;
}

} // namespace

const char* column_type_name(ColumnType t) {
    switch (t) {
    case ColumnType::number: return "number";
    case ColumnType::integer: return "integer";
    case ColumnType::text: return "text";
    case ColumnType::boolean: return "boolean";
    case ColumnType::choice: return "choice";
    }
    return "number";
}

std::optional<ColumnType> parse_column_type(const std::string& name) {
    for (ColumnType t : {ColumnType::number, ColumnType::integer, ColumnType::text, ColumnType::boolean, ColumnType::choice})
        if (name == column_type_name(t)) return t;
    return std::nullopt;
}

const TableColumn* TableSchema::column(const std::string& name) const {
    for (const auto& c : columns)
        if (c.name == name) return &c;
    return nullptr;
}

std::string check_schema(const TableSchema& s) {
    if (!valid_name(s.id, true)) return "table id \"" + s.id + "\" must be [a-z0-9_.-]";
    if (!valid_name(s.key, false)) return s.id + ": key column \"" + s.key + "\" must be [A-Za-z0-9_.]";
    std::set<std::string> names{s.key};
    for (const auto& c : s.columns) {
        if (!valid_name(c.name, false)) return s.id + ": column \"" + c.name + "\" must be [A-Za-z0-9_.]";
        if (!names.insert(c.name).second) return s.id + ": column \"" + c.name + "\" is declared twice";
        if (c.min && c.max && *c.min > *c.max) return s.id + "." + c.name + ": min is above max";
        if (c.type == ColumnType::choice && c.choices.empty()) return s.id + "." + c.name + ": a choice column needs choices";
        if (!c.default_value.is_null()) {
            const std::string why = check_cell(c, c.default_value);
            if (!why.empty()) return s.id + "." + c.name + ": the default " + why;
        }
    }
    return {};
}

std::vector<CellError> check_row(const TableSchema& s, TableRow& row) {
    std::vector<CellError> out;
    const JsonValue* k = cell(row, s.key);
    const std::string key = k != nullptr && k->is_string() ? k->s : std::string();
    if (k == nullptr || !k->is_string() || k->s.empty()) out.push_back({0, key, s.key, "the key is required (text)"});
    for (const auto& [name, value] : row) {
        if (name == s.key) continue;
        const TableColumn* c = s.column(name);
        if (c == nullptr) {
            out.push_back({0, key, name, "not a column of " + s.id});
            continue;
        }
        if (value.is_null()) {
            if (c->required) out.push_back({0, key, name, "is required"});
            continue;
        }
        const std::string why = check_cell(*c, value);
        if (!why.empty()) out.push_back({0, key, name, why});
    }
    for (const auto& c : s.columns) {
        if (row.count(c.name) != 0) continue;
        if (!c.default_value.is_null()) row[c.name] = c.default_value;
        else if (c.required) out.push_back({0, key, c.name, "is required"});
    }
    return out;
}

TableRows parse_rows(const TableSchema& schema, const std::string& text) {
    std::vector<std::pair<std::size_t, TableRow>> candidates;
    std::vector<CellError>                        errors;
    std::size_t line_no = 0, start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        std::string line = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
        ++line_no;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const bool blank = line.find_first_not_of(" \t") == std::string::npos;
        if (!blank) {
            JsonValue v;
            if (!jsonm::parse(line, v) || !v.is_object()) errors.push_back({line_no, "", "", "not a JSON object"});
            else candidates.emplace_back(line_no, *v.o);
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return finish(schema, std::move(candidates), std::move(errors));
}

TableRows check_rows(const TableSchema& schema, const JsonValue& rows) {
    std::vector<std::pair<std::size_t, TableRow>> candidates;
    std::vector<CellError>                        errors;
    if (!rows.is_array()) {
        errors.push_back({0, "", "", "rows must be an array of objects"});
        return finish(schema, {}, std::move(errors));
    }
    for (std::size_t i = 0; i < rows.a->size(); ++i) {
        const JsonValue& r = (*rows.a)[i];
        if (!r.is_object()) errors.push_back({i + 1, "", "", "not a JSON object"});
        else candidates.emplace_back(i + 1, *r.o);
    }
    return finish(schema, std::move(candidates), std::move(errors));
}

std::string serialize_rows(const TableSchema& schema, const std::vector<TableRow>& rows) {
    std::string out;
    for (const auto& row : rows) {
        std::string line = "{";
        bool first = true;
        auto put = [&](const std::string& name) {
            const JsonValue* v = cell(row, name);
            if (v == nullptr || v->is_null()) return;
            if (!first) line += ",";
            first = false;
            line += jsonm::serialize(str(name)) + ":" + jsonm::serialize(*v);
        };
        put(schema.key);
        for (const auto& c : schema.columns) put(c.name);
        out += line + "}\n";
    }
    return out;
}

JsonValue schema_json(const TableSchema& s) {
    JsonValue cols = JsonValue::make_array();
    for (const auto& c : s.columns) {
        JsonValue o = JsonValue::make_object();
        o.set("name", str(c.name));
        o.set("type", str(column_type_name(c.type)));
        o.set("unit", str(c.unit));
        o.set("min", c.min ? JsonValue::make_number(*c.min) : JsonValue::make_null());
        o.set("max", c.max ? JsonValue::make_number(*c.max) : JsonValue::make_null());
        o.set("default", c.default_value);
        o.set("required", JsonValue::make_bool(c.required));
        o.set("description", str(c.description));
        JsonValue choices = JsonValue::make_array();
        for (const auto& ch : c.choices) choices.push(str(ch));
        o.set("choices", std::move(choices));
        o.set("bind", str(c.bind));
        cols.push(std::move(o));
    }
    JsonValue out = JsonValue::make_object();
    out.set("id", str(s.id));
    out.set("title", str(s.title.empty() ? s.id : s.title));
    out.set("key", str(s.key));
    out.set("description", str(s.description));
    out.set("columns", std::move(cols));
    return out;
}

JsonValue rows_json(const std::vector<TableRow>& rows) {
    JsonValue out = JsonValue::make_array();
    for (const auto& r : rows) {
        JsonValue o = JsonValue::make_object();
        for (const auto& [k, v] : r) o.set(k, v);
        out.push(std::move(o));
    }
    return out;
}

JsonValue errors_json(const std::vector<CellError>& errors) {
    JsonValue out = JsonValue::make_array();
    for (const auto& e : errors) {
        JsonValue o = JsonValue::make_object();
        o.set("line", JsonValue::make_number(static_cast<double>(e.line)));
        o.set("key", str(e.key));
        o.set("column", str(e.column));
        o.set("why", str(e.why));
        out.push(std::move(o));
    }
    return out;
}

JsonValue diff_rows(const TableSchema& s, const std::vector<TableRow>& before, const std::vector<TableRow>& after) {
    std::map<std::string, const TableRow*> old_rows, new_rows;
    for (const auto& r : before) old_rows[key_of(s, r)] = &r;
    for (const auto& r : after) new_rows[key_of(s, r)] = &r;
    JsonValue out = JsonValue::make_array();
    auto entry = [&](const std::string& key, const std::string& column, const JsonValue& b, const JsonValue& a) {
        JsonValue o = JsonValue::make_object();
        o.set("key", str(key));
        o.set("column", str(column));
        o.set("before", b);
        o.set("after", a);
        out.push(std::move(o));
    };
    auto whole = [](const TableRow& r) {
        JsonValue o = JsonValue::make_object();
        for (const auto& [k, v] : r) o.set(k, v);
        return o;
    };
    for (const auto& r : after) {
        const std::string key = key_of(s, r);
        const auto it = old_rows.find(key);
        if (it == old_rows.end()) {
            entry(key, "", JsonValue::make_null(), whole(r));
            continue;
        }
        for (const auto& c : s.columns) {
            const JsonValue* b = cell(*it->second, c.name);
            const JsonValue* a = cell(r, c.name);
            const JsonValue  bv = b ? *b : JsonValue::make_null();
            const JsonValue  av = a ? *a : JsonValue::make_null();
            if (!same_value(bv, av)) entry(key, c.name, bv, av);
        }
    }
    for (const auto& r : before) {
        const std::string key = key_of(s, r);
        if (new_rows.count(key) == 0) entry(key, "", whole(r), JsonValue::make_null());
    }
    return out;
}

std::string bound_variable(const TableColumn& c, const std::string& key) {
    std::string v = c.bind;
    const std::string mark = "{key}";
    for (std::size_t at = v.find(mark); at != std::string::npos; at = v.find(mark, at + key.size()))
        v.replace(at, mark.size(), key);
    return v;
}

JsonValue compare_live(const TableSchema& s, const std::vector<TableRow>& rows, const LiveLookup& live) {
    JsonValue out = JsonValue::make_array();
    for (const auto& r : rows) {
        const std::string key = key_of(s, r);
        for (const auto& c : s.columns) {
            if (c.bind.empty()) continue;
            const std::string var = bound_variable(c, key);
            const JsonValue* t = cell(r, c.name);
            const JsonValue  tv = t ? *t : JsonValue::make_null();
            const auto lv = live ? live(var) : std::nullopt;
            JsonValue o = JsonValue::make_object();
            o.set("key", str(key));
            o.set("column", str(c.name));
            o.set("variable", str(var));
            o.set("table", tv);
            o.set("live", lv ? *lv : JsonValue::make_null());
            o.set("same", JsonValue::make_bool(lv && same_value(tv, *lv)));
            out.push(std::move(o));
        }
    }
    return out;
}

} // namespace ergo::studio::host
