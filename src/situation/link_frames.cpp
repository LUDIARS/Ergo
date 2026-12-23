#include "link_frames.h"

#include "json_util.h"

#include <utility>

namespace ergo::situation::detail {

namespace {

jsonm::JsonValue text(const std::string& s) { return jsonm::JsonValue::make_string(s); }

/// A frame whose body is an already serialized JSON document (report / recipe).
jsonm::JsonValue embedded(const std::string& json) {
    jsonm::JsonValue value;
    if (!jsonm::parse(json, value, small_document_limits(4 * 1024 * 1024))) return jsonm::JsonValue::make_object();
    return value;
}

struct FactRow {
    std::string name;
    Value       value;
    bool        overridden = false;
};

std::string state_json(const Snapshot& snapshot, const Directive& directive, const std::vector<FactRow>& facts,
                       std::size_t fact_count, const StageDirector* director) {
    auto root = jsonm::JsonValue::make_object();
    root.set("type", text("state"));

    auto layers = jsonm::JsonValue::make_array();
    for (const LayerSnapshot& layer : snapshot.layers) {
        auto item = jsonm::JsonValue::make_object();
        item.set("layer", text(layer.layer));
        item.set("active", text(layer.active));
        item.set("candidate", text(layer.candidate));
        item.set("pinned", text(layer.pinned));
        layers.push(std::move(item));
    }
    root.set("layers", std::move(layers));

    auto definitions = jsonm::JsonValue::make_array();
    for (const DefinitionSnapshot& def : snapshot.definitions) {
        auto item = jsonm::JsonValue::make_object();
        item.set("id", text(def.id));
        item.set("when", text(to_string(def.when)));
        auto missing = jsonm::JsonValue::make_array();
        for (const std::string& fact : def.missing) missing.push(text(fact));
        item.set("missing", std::move(missing));
        definitions.push(std::move(item));
    }
    root.set("definitions", std::move(definitions));

    auto fact_list = jsonm::JsonValue::make_array();
    for (std::size_t i = 0; i < fact_count && i < facts.size(); ++i) {
        auto item = jsonm::JsonValue::make_object();
        item.set("fact", text(facts[i].name));
        item.set("value", value_to_json(facts[i].value));
        item.set("override", jsonm::JsonValue::make_bool(facts[i].overridden));
        fact_list.push(std::move(item));
    }
    root.set("facts", std::move(fact_list));
    if (fact_count < facts.size()) root.set("truncated", jsonm::JsonValue::make_bool(true));

    auto values  = jsonm::JsonValue::make_object();
    auto changed = jsonm::JsonValue::make_array();
    for (const DirectiveValue& value : directive.values) {
        values.set(value.key, value_to_json(value.value));
        if (value.changed) changed.push(text(value.key));
    }
    root.set("values", std::move(values));
    root.set("changed", std::move(changed));
    root.set("stage", text(director ? to_string(director->phase()) : "none"));
    return jsonm::serialize(root);
}

} // namespace

std::string hello_frame(const std::string& app, const std::vector<std::string>& caps, const std::string& set_hash) {
    auto root = jsonm::JsonValue::make_object();
    root.set("type", text("hello"));
    root.set("app", text(app));
    root.set("proto", jsonm::JsonValue::make_number(1));
    auto list = jsonm::JsonValue::make_array();
    for (const std::string& cap : caps) list.push(text(cap));
    root.set("caps", std::move(list));
    root.set("set_hash", text(set_hash));
    return jsonm::serialize(root);
}

std::string ack_frame(double seq, bool ok, const std::string& error) {
    auto root = jsonm::JsonValue::make_object();
    root.set("type", text("ack"));
    root.set("seq", jsonm::JsonValue::make_number(seq));
    root.set("ok", jsonm::JsonValue::make_bool(ok));
    root.set("error", text(error));
    return jsonm::serialize(root);
}

std::string state_frame(const Runtime& runtime, const Facts& facts, const StageDirector* director,
                        std::size_t max_bytes) {
    const Snapshot       snapshot = runtime.snapshot(&facts);
    std::vector<FactRow> rows;
    facts.for_each([&rows](const std::string& name, const Value& value, bool overridden) {
        FactRow row;
        row.name       = name;
        row.value      = value;
        row.overridden = overridden;
        rows.push_back(std::move(row));
    });
    std::size_t count = rows.size();
    std::string frame = state_json(snapshot, runtime.directive(), rows, count, director);
    while (frame.size() > max_bytes && count > 0) {
        count /= 2;
        frame = state_json(snapshot, runtime.directive(), rows, count, director);
    }
    return frame;
}

std::string stage_report_frame(const StageReport& report, StagePhase phase) {
    auto root = jsonm::JsonValue::make_object();
    root.set("type", text("stage_report"));
    root.set("phase", text(to_string(phase)));
    root.set("report", embedded(to_json(report)));
    return jsonm::serialize(root);
}

std::string stage_captured_frame(double seq, const StageRecipe& recipe) {
    auto root = jsonm::JsonValue::make_object();
    root.set("type", text("stage_captured"));
    root.set("seq", jsonm::JsonValue::make_number(seq));
    root.set("recipe", embedded(to_json(recipe)));
    return jsonm::serialize(root);
}

} // namespace ergo::situation::detail
