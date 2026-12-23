#include "situation_json.h"

#include "../common/json_parse.h"

namespace ergo::studio::plugins::situation {
namespace sit = ergo::situation;

namespace {

JsonValue count(std::size_t n) { return jnum(static_cast<double>(n)); }

JsonValue value_json(const sit::Value& value) {
    if (value.is_bool()) return jbool(value.b);
    if (value.is_number()) return jnum(value.n);
    return jstr(value.s);
}

/// Serialized JSON back to a value (an empty object when it does not parse).
JsonValue embedded(const std::string& json) {
    auto value = parse_json(json);
    return value ? *value : JsonValue::make_object();
}

JsonValue layers_json(const sit::Set& set) {
    JsonValue out = JsonValue::make_array();
    for (const sit::LayerDef& layer : set.layers) {
        out.push(jobj({{"id", jstr(layer.id)}, {"title", jstr(layer.title.empty() ? layer.id : layer.title)}}));
    }
    return out;
}

JsonValue keys_json(const sit::Set& set) {
    JsonValue out = JsonValue::make_array();
    for (const sit::KeyDef& key : set.keys) {
        JsonValue item = jobj({{"key", jstr(key.key)},
                               {"channel", jstr(key.channel)},
                               {"title", jstr(key.title)},
                               {"type", jstr(sit::to_string(key.type))},
                               {"default", value_json(key.def)},
                               {"blend", jstr(sit::to_string(key.blend))},
                               {"apply", jstr(sit::to_string(key.apply))}});
        if (key.has_min) item.set("min", jnum(key.min));
        if (key.has_max) item.set("max", jnum(key.max));
        out.push(std::move(item));
    }
    return out;
}

JsonValue facts_json(const sit::Set& set) {
    JsonValue out = JsonValue::make_array();
    for (const sit::FactDef& fact : set.facts) {
        out.push(jobj({{"fact", jstr(fact.fact)},
                       {"title", jstr(fact.title)},
                       {"type", jstr(sit::to_string(fact.type))},
                       {"source", jstr(fact.source)},
                       {"ref", jstr(fact.ref)}}));
    }
    return out;
}

/// Needs of `def` that the lock does not resolve.
std::size_t unresolved_needs(const sit::Definition& def, const sit::AssetLock& lock) {
    std::size_t n = 0;
    for (const sit::Need& need : def.needs) {
        const sit::LockEntry* entry = lock.find(need.asset);
        if (entry == nullptr || entry->state != sit::LockState::Resolved) ++n;
    }
    return n;
}

std::size_t count_findings(const std::vector<sit::Finding>& findings, const std::string& id, sit::Severity severity) {
    std::size_t n = 0;
    for (const sit::Finding& finding : findings) {
        if (finding.situation == id && finding.severity == severity) ++n;
    }
    return n;
}

std::size_t count_stages(const sit::Set& set, const std::string& id) {
    std::size_t n = 0;
    for (const sit::StageRecipe& recipe : set.stages) {
        if (recipe.situation == id) ++n;
    }
    return n;
}

JsonValue definition_rows(const sit::LoadResult& loaded) {
    JsonValue out = JsonValue::make_array();
    for (const sit::Definition& def : loaded.set->definitions) {
        out.push(jobj({{"id", jstr(def.id)},
                       {"title", jstr(def.title.empty() ? def.id : def.title)},
                       {"layer", jstr(def.layer)},
                       {"priority", jnum(def.priority)},
                       {"errors", count(count_findings(loaded.findings, def.id, sit::Severity::Error))},
                       {"warnings", count(count_findings(loaded.findings, def.id, sit::Severity::Warning))},
                       {"needs_missing", count(unresolved_needs(def, *loaded.lock))},
                       {"stages", count(count_stages(*loaded.set, def.id))}}));
    }
    return out;
}

JsonValue stage_json(const sit::StageRecipe& recipe) {
    return jobj({{"id", jstr(recipe.id)},
                 {"situation", jstr(recipe.situation)},
                 {"title", jstr(recipe.title)},
                 {"recipe", embedded(sit::to_json(recipe))}});
}

JsonValue lock_entry_json(const sit::LockEntry& entry) {
    JsonValue tags = JsonValue::make_array();
    for (const std::string& tag : entry.tags) tags.push(jstr(tag));
    return jobj({{"asset", jstr(entry.asset)},
                 {"kind", jstr(entry.kind)},
                 {"state", jstr(sit::to_string(entry.state))},
                 {"file", jstr(entry.file)},
                 {"name", jstr(entry.name)},
                 {"by", jstr(entry.by)},
                 {"tags", tags}});
}

JsonValue needs_json(const sit::Definition& def, const sit::AssetLock& lock) {
    JsonValue out = JsonValue::make_array();
    for (const sit::Need& need : def.needs) {
        const sit::LockEntry* entry = lock.find(need.asset);
        out.push(jobj({{"id", jstr(need.id)},
                       {"asset", jstr(need.asset)},
                       {"kind", jstr(need.kind)},
                       {"state", jstr(entry != nullptr ? sit::to_string(entry->state) : "missing")},
                       {"file", jstr(entry != nullptr ? entry->file : std::string())},
                       {"name", jstr(entry != nullptr ? entry->name : std::string())}}));
    }
    return out;
}

} // namespace

JsonValue finding_json(const sit::Finding& finding) {
    return jobj({{"severity", jstr(sit::to_string(finding.severity))},
                 {"code", jstr(finding.code)},
                 {"situation", jstr(finding.situation)},
                 {"path", jstr(finding.path)},
                 {"message", jstr(finding.message)}});
}

JsonValue findings_json(const std::vector<sit::Finding>& findings) {
    JsonValue out = JsonValue::make_array();
    for (const sit::Finding& finding : findings) out.push(finding_json(finding));
    return out;
}

JsonValue set_json(const sit::LoadResult& loaded) {
    std::size_t errors = 0, warnings = 0;
    for (const sit::Finding& finding : loaded.findings) {
        if (finding.severity == sit::Severity::Error) ++errors;
        else ++warnings;
    }
    return jobj({{"configured", jbool(true)},
                 {"usable", jbool(loaded.ok())},
                 {"errors", count(errors)},
                 {"warnings", count(warnings)},
                 {"set_hash", jstr(sit::set_hash(*loaded.set, loaded.lock.get()))},
                 {"layers", layers_json(*loaded.set)},
                 {"keys", keys_json(*loaded.set)},
                 {"facts", facts_json(*loaded.set)},
                 {"definitions", definition_rows(loaded)}});
}

JsonValue definition_json(const sit::LoadResult& loaded, const std::string& id) {
    const sit::Definition* def = loaded.set->find_definition(id);
    if (def == nullptr) return JsonValue::make_null();
    std::vector<sit::Finding> own;
    for (const sit::Finding& finding : loaded.findings) {
        if (finding.situation == id) own.push_back(finding);
    }
    JsonValue stages = JsonValue::make_array();
    for (const sit::StageRecipe& recipe : loaded.set->stages) {
        if (recipe.situation == id) stages.push(stage_json(recipe));
    }
    return jobj({{"definition", embedded(def->source_json.empty() ? sit::to_json(*def) : def->source_json)},
                 {"findings", findings_json(own)},
                 {"stages", stages},
                 {"needs", needs_json(*def, *loaded.lock)}});
}

JsonValue stages_json(const sit::Set& set) {
    JsonValue out = JsonValue::make_array();
    for (const sit::StageRecipe& recipe : set.stages) out.push(stage_json(recipe));
    return out;
}

JsonValue lock_json(const sit::AssetLock& lock) {
    JsonValue out = JsonValue::make_array();
    for (const sit::LockEntry& entry : lock.entries) out.push(lock_entry_json(entry));
    return out;
}

} // namespace ergo::studio::plugins::situation
