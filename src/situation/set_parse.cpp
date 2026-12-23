#include "set_parse.h"

#include <utility>

namespace ergo::situation::detail {

namespace {

constexpr double kMaxKeyMagnitude = 1.0e12;

void read_transition(const jsonm::JsonValue* v, const std::string& situation, const std::string& path, bool& has_in,
                     double& in_ms, bool& has_out, double& out_ms, std::vector<Finding>& findings) {
    if (!v) return;
    bool bad = false;
    if (v->is_object()) {
        has_in  = number_member(*v, "in_ms", 0.0, kMaxTransitionMs, in_ms, bad);
        has_out = number_member(*v, "out_ms", 0.0, kMaxTransitionMs, out_ms, bad);
    } else {
        bad = true;
    }
    if (bad) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", situation, path,
                                        "transition needs in_ms / out_ms in 0..600000"));
    }
}

bool read_hold(const jsonm::JsonValue* v, const std::string& situation, const std::string& path, const char* what,
               int& out, std::vector<Finding>& findings) {
    if (!v) return false;
    bool bad = !v->is_object();
    const bool ok = !bad && int_member(*v, "hold", 0, kMaxHold, out, bad);
    if (bad) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", situation, path,
                                        std::string(what) + ".hold must be an integer in 0..100000"));
    }
    return ok;
}

bool blend_from_string(const std::string& text, Blend& out) {
    if (text == "linear") {
        out = Blend::Linear;
    } else if (text == "step" || text.empty()) {
        out = Blend::Step;
    } else {
        return false;
    }
    return true;
}

bool apply_from_string(const std::string& text, Apply& out) {
    if (text == "frame" || text.empty()) {
        out = Apply::Frame;
    } else if (text == "swap") {
        out = Apply::Swap;
    } else if (text == "rebuild") {
        out = Apply::Rebuild;
    } else {
        return false;
    }
    return true;
}

void read_needs(const jsonm::JsonValue* v, const std::string& path, Definition& out, std::vector<Finding>& findings) {
    if (!v) return;
    if (!v->is_array() || !v->a || v->a->size() > kMaxNeeds) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", out.id, path,
                                        "needs must be a list of at most " + std::to_string(kMaxNeeds) + " entries"));
        return;
    }
    for (const jsonm::JsonValue& item : *v->a) {
        Need need;
        if (item.is_object()) {
            need.id    = string_member(item, "id");
            need.asset = string_member(item, "asset");
            need.kind  = string_member(item, "kind");
        }
        if (need.asset.empty()) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", out.id, path, "a needs entry has no asset"));
            continue;
        }
        out.needs.push_back(std::move(need));
    }
}

void read_channels(const jsonm::JsonValue* v, const std::string& path, Definition& out,
                   std::vector<Finding>& findings) {
    if (!v) return;
    if (!v->is_object() || !v->o) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", out.id, path, "channels must be an object"));
        return;
    }
    for (const auto& [channel, body] : *v->o) {
        const jsonm::JsonValue* values = body.find("values");
        if (!values) continue;
        if (!values->is_object() || !values->o) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", out.id, path,
                                            "channels." + channel + ".values must be an object"));
            continue;
        }
        for (const auto& [key, item] : *values->o) {
            KeyValue kv;
            kv.channel = channel;
            kv.key     = key;
            if (!value_from_json(item, kv.value)) {
                findings.push_back(make_finding(Severity::Error, "SIT-C02", out.id, path,
                                                "value of '" + key + "' is not a bool, a number or a string"));
                continue;
            }
            if (out.values.size() >= kMaxKeys) {
                findings.push_back(make_finding(Severity::Error, "SIT-C09", out.id, path,
                                                "more than " + std::to_string(kMaxKeys) + " values"));
                return;
            }
            out.values.push_back(std::move(kv));
        }
    }
}

jsonm::JsonValue transition_to_json(bool has_in, double in_ms, bool has_out, double out_ms) {
    auto t = jsonm::JsonValue::make_object();
    if (has_in) t.set("in_ms", jsonm::JsonValue::make_number(in_ms));
    if (has_out) t.set("out_ms", jsonm::JsonValue::make_number(out_ms));
    return t;
}

jsonm::JsonValue hold_to_json(int hold) {
    auto h = jsonm::JsonValue::make_object();
    h.set("hold", jsonm::JsonValue::make_number(hold));
    return h;
}

} // namespace

Finding make_finding(Severity severity, const char* code, const std::string& situation, const std::string& path,
                     std::string message) {
    Finding f;
    f.severity  = severity;
    f.code      = code;
    f.situation = situation;
    f.path      = path;
    f.message   = std::move(message);
    return f;
}

void read_set_object(const jsonm::JsonValue& root, const std::string& path, Set& set, std::vector<Finding>& findings) {
    const std::string unit = string_member(root, "unit");
    if (unit == "page") {
        set.unit = Unit::Page;
    } else if (unit == "tick" || unit.empty()) {
        set.unit = Unit::Tick;
    } else {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path, "unit must be tick or page"));
    }
    const jsonm::JsonValue* layers = root.find("layers");
    if (!layers || !layers->is_array() || !layers->a || layers->a->empty()) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path, "layers must list 1..16 layers"));
    } else if (layers->a->size() > kMaxLayers) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path,
                                        "more than " + std::to_string(kMaxLayers) + " layers"));
    } else {
        for (const jsonm::JsonValue& item : *layers->a) {
            LayerDef layer;
            if (item.is_object()) {
                layer.id    = string_member(item, "id");
                layer.title = string_member(item, "title");
            }
            set.layers.push_back(std::move(layer));   // a bad or duplicate id is reported by check_set (SIT-C01)
        }
    }
    bool bad = false;
    int_member(root, "enter_hold", 0, kMaxHold, set.enter_hold, bad);
    int_member(root, "exit_hold", 0, kMaxHold, set.exit_hold, bad);
    if (bad) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path,
                                        "enter_hold / exit_hold must be integers in 0..100000"));
    }
    bool has_in = false, has_out = false;
    read_transition(root.find("transition"), "", path, has_in, set.in_ms, has_out, set.out_ms, findings);
}

void read_keys(const jsonm::JsonValue* list, const std::string& path, Set& set, std::vector<Finding>& findings) {
    if (!list || !list->is_array() || !list->a) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path, "keys must be a list"));
        return;
    }
    if (list->a->size() > kMaxKeys) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path,
                                        "more than " + std::to_string(kMaxKeys) + " keys"));
        return;
    }
    for (const jsonm::JsonValue& item : *list->a) {
        KeyDef key;
        key.key = item.is_object() ? string_member(item, "key") : std::string();
        if (key.key.empty()) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path, "a keys entry has no key"));
            continue;
        }
        key.channel = string_member(item, "channel");
        key.title   = string_member(item, "title");
        bool bad    = !value_type_from_string(string_member(item, "type"), key.type);
        bad         = !blend_from_string(string_member(item, "blend"), key.blend) || bad;
        bad         = !apply_from_string(string_member(item, "apply"), key.apply) || bad;
        key.has_min = number_member(item, "min", -kMaxKeyMagnitude, kMaxKeyMagnitude, key.min, bad);
        key.has_max = number_member(item, "max", -kMaxKeyMagnitude, kMaxKeyMagnitude, key.max, bad);
        if (bad) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path,
                                            "key '" + key.key + "' has an unknown type / blend / apply or a bad min / max"));
            continue;
        }
        switch (key.type) {
            case ValueType::Bool:   key.def = Value::boolean(false); break;
            case ValueType::Number: key.def = Value::number(0.0); break;
            case ValueType::String: key.def = Value::text(""); break;
        }
        if (const jsonm::JsonValue* def = item.find("default")) {
            Value v;
            // A default of the wrong type is kept so check_set can report it (SIT-C02).
            if (value_from_json(*def, v)) key.def = std::move(v);
        }
        set.keys.push_back(std::move(key));
    }
}

void read_facts(const jsonm::JsonValue* list, const std::string& path, Set& set, std::vector<Finding>& findings) {
    if (!list || !list->is_array() || !list->a) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path, "facts must be a list"));
        return;
    }
    if (list->a->size() > kMaxFactDefs) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path,
                                        "more than " + std::to_string(kMaxFactDefs) + " facts"));
        return;
    }
    for (const jsonm::JsonValue& item : *list->a) {
        FactDef fact;
        fact.fact = item.is_object() ? string_member(item, "fact") : std::string();
        if (fact.fact.empty() || !value_type_from_string(string_member(item, "type"), fact.type)) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", path,
                                            "a facts entry needs a fact and a type (bool / number / string)"));
            continue;
        }
        fact.title  = string_member(item, "title");
        fact.source = string_member(item, "source");
        fact.ref    = string_member(item, "ref");
        set.facts.push_back(std::move(fact));
    }
}

bool read_definition(const jsonm::JsonValue& root, const std::string& path, Definition& out,
                     std::vector<Finding>& findings) {
    out.id = string_member(root, "id");
    if (out.id.empty()) {
        findings.push_back(make_finding(Severity::Error, "SIT-C01", "", path, "the definition has no id"));
        return false;
    }
    out.title = string_member(root, "title");
    out.layer = string_member(root, "layer");
    bool bad = false;
    int_member(root, "priority", -1000000, 1000000, out.priority, bad);
    if (bad) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", out.id, path,
                                        "priority must be an integer in -1000000..1000000"));
    }
    if (const jsonm::JsonValue* when = root.find("when")) {
        std::string err;
        if (condition_from_json(*when, out.when, err)) {
            out.has_when = true;
        } else {
            out.when_invalid = true;
            // Too many nodes is a limit (C09); everything else is the shape of the condition (C03).
            const bool limit = err.rfind("more than", 0) == 0;
            findings.push_back(make_finding(Severity::Error, limit ? "SIT-C09" : "SIT-C03", out.id, path,
                                            "when: " + err));
        }
    }
    out.has_enter_hold = read_hold(root.find("enter"), out.id, path, "enter", out.enter_hold, findings);
    out.has_exit_hold  = read_hold(root.find("exit"), out.id, path, "exit", out.exit_hold, findings);
    read_transition(root.find("transition"), out.id, path, out.has_in_ms, out.in_ms, out.has_out_ms, out.out_ms,
                    findings);
    read_needs(root.find("needs"), path, out, findings);
    read_channels(root.find("channels"), path, out, findings);
    out.source_json = jsonm::serialize(root);
    return true;
}

jsonm::JsonValue definition_to_json(const Definition& def, bool runtime_only) {
    auto root = jsonm::JsonValue::make_object();
    if (!runtime_only && !def.source_json.empty()) {
        jsonm::JsonValue source;
        if (parse_object(def.source_json, 1024 * 1024, source)) root = std::move(source);
    }
    // Known members are written from the struct; a member the struct no longer has is removed.
    auto put = [&root](const char* key, bool present, jsonm::JsonValue value) {
        if (present) root.set(key, std::move(value));
        else if (root.o) root.o->erase(key);
    };
    if (!runtime_only) {
        root.set("schema", jsonm::JsonValue::make_string("ergo-situation-v1"));
        put("title", !def.title.empty(), jsonm::JsonValue::make_string(def.title));
    }
    root.set("id", jsonm::JsonValue::make_string(def.id));
    root.set("layer", jsonm::JsonValue::make_string(def.layer));
    root.set("priority", jsonm::JsonValue::make_number(def.priority));
    put("when", def.has_when, def.has_when ? condition_to_json(def.when) : jsonm::JsonValue::make_null());
    put("enter", def.has_enter_hold, hold_to_json(def.enter_hold));
    put("exit", def.has_exit_hold, hold_to_json(def.exit_hold));
    put("transition", def.has_in_ms || def.has_out_ms,
        transition_to_json(def.has_in_ms, def.in_ms, def.has_out_ms, def.out_ms));

    auto needs = jsonm::JsonValue::make_array();
    for (const Need& need : def.needs) {
        auto item = jsonm::JsonValue::make_object();
        if (!need.id.empty()) item.set("id", jsonm::JsonValue::make_string(need.id));
        item.set("asset", jsonm::JsonValue::make_string(need.asset));
        if (!need.kind.empty()) item.set("kind", jsonm::JsonValue::make_string(need.kind));
        needs.push(std::move(item));
    }
    put("needs", !def.needs.empty(), std::move(needs));

    // channels: keep unknown members of each channel object, replace its `values`.
    jsonm::JsonValue channels = jsonm::JsonValue::make_object();
    if (const jsonm::JsonValue* old = root.find("channels"); old && old->is_object() && old->o) {
        for (const auto& [name, body] : *old->o) {
            if (!body.is_object()) continue;
            jsonm::JsonValue copy = jsonm::JsonValue::make_object();
            if (body.o) {
                for (const auto& [member, value] : *body.o) {
                    if (member != "values") copy.set(member, value);
                }
            }
            channels.set(name, std::move(copy));
        }
    }
    for (const KeyValue& kv : def.values) {
        if (!channels.find(kv.channel)) channels.set(kv.channel, jsonm::JsonValue::make_object());
        jsonm::JsonValue& body = (*channels.o)[kv.channel];
        if (!body.find("values")) body.set("values", jsonm::JsonValue::make_object());
        (*body.o)["values"].set(kv.key, value_to_json(kv.value));
    }
    // Decide before the move: the order in which call arguments are evaluated is not fixed, and
    // a compiler that builds the by-value parameter first would see an emptied `channels` here.
    const bool has_channels = channels.o && !channels.o->empty();
    put("channels", has_channels, std::move(channels));
    return root;
}

jsonm::JsonValue set_object_to_json(const Set& set) {
    auto root = jsonm::JsonValue::make_object();
    root.set("unit", jsonm::JsonValue::make_string(to_string(set.unit)));
    auto layers = jsonm::JsonValue::make_array();
    for (const LayerDef& layer : set.layers) {
        auto item = jsonm::JsonValue::make_object();
        item.set("id", jsonm::JsonValue::make_string(layer.id));
        layers.push(std::move(item));
    }
    root.set("layers", std::move(layers));
    root.set("enter_hold", jsonm::JsonValue::make_number(set.enter_hold));
    root.set("exit_hold", jsonm::JsonValue::make_number(set.exit_hold));
    root.set("transition", transition_to_json(true, set.in_ms, true, set.out_ms));
    return root;
}

jsonm::JsonValue keys_to_json(const Set& set) {
    auto keys = jsonm::JsonValue::make_array();
    for (const KeyDef& key : set.keys) {
        auto item = jsonm::JsonValue::make_object();
        item.set("key", jsonm::JsonValue::make_string(key.key));
        if (!key.channel.empty()) item.set("channel", jsonm::JsonValue::make_string(key.channel));
        item.set("type", jsonm::JsonValue::make_string(to_string(key.type)));
        if (key.has_min) item.set("min", jsonm::JsonValue::make_number(key.min));
        if (key.has_max) item.set("max", jsonm::JsonValue::make_number(key.max));
        item.set("default", value_to_json(key.def));
        item.set("blend", jsonm::JsonValue::make_string(to_string(key.blend)));
        item.set("apply", jsonm::JsonValue::make_string(to_string(key.apply)));
        keys.push(std::move(item));
    }
    return keys;
}

} // namespace ergo::situation::detail
