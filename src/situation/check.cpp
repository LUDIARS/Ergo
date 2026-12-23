#include "ergo/situation/check.h"

#include "set_parse.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace ergo::situation {

namespace {

using detail::make_finding;

void check_limits(const Set& set, std::vector<Finding>& out) {
    const auto over = [&out](std::size_t n, std::size_t max, const char* what) {
        if (n > max) {
            out.push_back(make_finding(Severity::Error, "SIT-C09", "", "",
                                       std::to_string(n) + " " + what + " (at most " + std::to_string(max) + ")"));
        }
    };
    over(set.layers.size(), kMaxLayers, "layers");
    over(set.keys.size(), kMaxKeys, "keys");
    over(set.definitions.size(), kMaxDefinitions, "definitions");
    over(set.facts.size(), kMaxFactDefs, "facts");
    over(set.stages.size(), kMaxStages, "stage recipes");
    if (set.layers.empty()) {
        out.push_back(make_finding(Severity::Error, "SIT-C09", "", "set.json", "a set needs at least one layer"));
    }
}

void check_layers(const Set& set, std::vector<Finding>& out) {
    std::set<std::string> seen;
    for (const LayerDef& layer : set.layers) {
        if (!is_valid_id(layer.id)) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", "", "set.json",
                                       "layer id '" + layer.id + "' is not [a-z0-9][a-z0-9-]{0,63}"));
        } else if (!seen.insert(layer.id).second) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", "", "set.json",
                                       "layer id '" + layer.id + "' is listed twice"));
        }
    }
}

bool in_range(const KeyDef& key, double n) {
    return !(key.has_min && n < key.min) && !(key.has_max && n > key.max);
}

void check_keys(const Set& set, std::vector<Finding>& out) {
    std::set<std::string> seen;
    for (const KeyDef& key : set.keys) {
        const auto bad = [&](std::string message) {
            out.push_back(make_finding(Severity::Error, "SIT-C02", "", "keys.json",
                                       "key '" + key.key + "': " + std::move(message)));
        };
        if (!is_valid_key_name(key.key)) bad("the name is not [a-z0-9_.]{1,96}");
        if (!seen.insert(key.key).second) bad("listed twice");
        if (key.type != ValueType::Number && key.blend == Blend::Linear) bad("linear blend needs a number");
        if (key.type != ValueType::Number && (key.has_min || key.has_max)) bad("only a number has min / max");
        if (key.has_min && key.has_max && key.min > key.max) bad("min is greater than max");
        if (key.def.type != key.type) {
            bad("the default is not a " + std::string(to_string(key.type)));
        } else if (key.type == ValueType::Number && !in_range(key, key.def.n)) {
            bad("the default is outside min..max");
        }
    }
}

void check_condition(const Set& set, const Definition& def, const Condition& cond, std::vector<Finding>& out) {
    if (cond.kind != CondKind::Fact) {
        if (cond.kind == CondKind::Not && cond.children.size() != 1) {
            out.push_back(make_finding(Severity::Error, "SIT-C03", def.id, "when", "`not` takes exactly one node"));
        }
        for (const Condition& child : cond.children) check_condition(set, def, child, out);
        return;
    }
    if (cond.fact.empty()) {
        out.push_back(make_finding(Severity::Error, "SIT-C03", def.id, "when", "a fact node has no fact"));
        return;
    }
    if (cond.op == CondOp::In && !cond.has_range && cond.options.empty()) {
        out.push_back(make_finding(Severity::Error, "SIT-C03", def.id, "when",
                                   "`in` on '" + cond.fact + "' has an empty list"));
    }
    if (cond.op == CondOp::In && cond.has_range && !(cond.range_from < cond.range_to)) {
        out.push_back(make_finding(Severity::Error, "SIT-C03", def.id, "when",
                                   "`in` on '" + cond.fact + "' needs from < to"));
    }
    const FactDef* fact = set.find_fact(cond.fact);
    if (!fact) {
        out.push_back(make_finding(Severity::Warning, "SIT-C04", def.id, "when",
                                   "fact '" + cond.fact + "' is not listed in facts.json"));
        return;
    }
    bool type_ok = true;
    switch (cond.op) {
        case CondOp::Exists: break;
        case CondOp::In:
            if (cond.has_range) {
                type_ok = fact->type == ValueType::Number;
            } else {
                type_ok = std::any_of(cond.options.begin(), cond.options.end(),
                                      [fact](const Value& v) { return v.type == fact->type; });
            }
            break;
        case CondOp::Eq:
        case CondOp::Ne:
            type_ok = cond.value.type == fact->type;
            break;
        case CondOp::Lt:
        case CondOp::Le:
        case CondOp::Gt:
        case CondOp::Ge:
            type_ok = cond.value.type == fact->type && fact->type == ValueType::Number;
            break;
    }
    if (!type_ok) {
        out.push_back(make_finding(Severity::Warning, "SIT-C04", def.id, "when",
                                   "fact '" + cond.fact + "' is a " + to_string(fact->type) +
                                       ", which '" + to_string(cond.op) + "' cannot compare with this value"));
    }
}

void check_values(const Set& set, const Definition& def, std::vector<Finding>& out) {
    std::set<std::string> seen;
    for (const KeyValue& kv : def.values) {
        const auto bad = [&](std::string message) {
            out.push_back(make_finding(Severity::Error, "SIT-C02", def.id, "channels." + kv.channel,
                                       "key '" + kv.key + "': " + std::move(message)));
        };
        const KeyDef* key = set.find_key(kv.key);
        if (!key) {
            bad("not listed in keys.json");
            continue;
        }
        if (!seen.insert(kv.key).second) bad("written twice");
        if (!key->channel.empty() && key->channel != kv.channel) bad("belongs to channel '" + key->channel + "'");
        if (kv.value.type != key->type) {
            bad("the value is not a " + std::string(to_string(key->type)));
        } else if (key->type == ValueType::Number && !in_range(*key, kv.value.n)) {
            bad("the value is outside min..max");
        }
    }
}

void check_needs(const Definition& def, const AssetLock* lock, std::vector<Finding>& out) {
    if (def.needs.size() > kMaxNeeds) {
        out.push_back(make_finding(Severity::Error, "SIT-C09", def.id, "needs",
                                   "more than " + std::to_string(kMaxNeeds) + " needs"));
    }
    if (!lock) return;
    for (const Need& need : def.needs) {
        const LockEntry* entry = lock->find(need.asset);
        if (!entry) {
            out.push_back(make_finding(Severity::Warning, "SIT-C06", def.id, "needs",
                                       "'" + need.asset + "' is not in the asset lock"));
        } else if (entry->state != LockState::Resolved) {
            out.push_back(make_finding(Severity::Warning, "SIT-C06", def.id, "needs",
                                       "'" + need.asset + "' is " + to_string(entry->state)));
        }
    }
}

void check_definitions(const Set& set, const AssetLock* lock, std::vector<Finding>& out) {
    std::set<std::string>                              ids;
    std::map<std::pair<std::string, int>, std::string> by_priority;
    for (const Definition& def : set.definitions) {
        if (!is_valid_id(def.id)) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", def.id, "id",
                                       "id '" + def.id + "' is not [a-z0-9][a-z0-9-]{0,63}"));
        } else if (!ids.insert(def.id).second) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", def.id, "id", "the id is used twice"));
        }
        if (set.layer_index(def.layer) < 0) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", def.id, "layer",
                                       "unknown layer '" + def.layer + "'"));
        } else {
            const auto [it, fresh] = by_priority.emplace(std::make_pair(def.layer, def.priority), def.id);
            if (!fresh) {
                out.push_back(make_finding(Severity::Warning, "SIT-C05", def.id, "priority",
                                           "same layer and priority as '" + it->second + "' (id order decides)"));
            }
        }
        if (def.has_when) {
            if (condition_depth(def.when) > kMaxConditionDepth) {
                out.push_back(make_finding(Severity::Error, "SIT-C03", def.id, "when",
                                           "nested deeper than " + std::to_string(kMaxConditionDepth)));
            } else if (condition_node_count(def.when) > kMaxConditionNodes) {
                out.push_back(make_finding(Severity::Error, "SIT-C09", def.id, "when",
                                           "more than " + std::to_string(kMaxConditionNodes) + " nodes"));
            } else {
                check_condition(set, def, def.when, out);
            }
        } else if (!def.when_invalid) {
            out.push_back(make_finding(Severity::Warning, "SIT-C07", def.id, "when",
                                       "no `when`: active only when pinned or staged"));
        }
        check_values(set, def, out);
        check_needs(def, lock, out);
    }
}

void check_stages(const Set& set, std::vector<Finding>& out) {
    std::set<std::string> ids;
    for (const StageRecipe& recipe : set.stages) {
        const std::string path = "stages/" + stage_file_name(recipe.id);
        if (!is_valid_recipe_id(recipe.id)) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", recipe.id, path, "the recipe id is malformed"));
        } else if (!ids.insert(recipe.id).second) {
            out.push_back(make_finding(Severity::Error, "SIT-C01", recipe.id, path, "the recipe id is used twice"));
        }
        if (!recipe.situation.empty() && !set.find_definition(recipe.situation)) {
            out.push_back(make_finding(Severity::Error, "SIT-C08", recipe.id, path,
                                       "unknown situation '" + recipe.situation + "'"));
        }
        for (const std::string& file : recipe.scenes) {
            if (!is_contained_relative_path(file)) {
                out.push_back(make_finding(Severity::Error, "SIT-C08", recipe.id, path,
                                           "scene file '" + file + "' leaves the scene root"));
            }
        }
    }
}

void check_lock_paths(const AssetLock* lock, std::vector<Finding>& out) {
    if (!lock) return;
    for (const LockEntry& entry : lock->entries) {
        if (!entry.file.empty() && !is_contained_relative_path(entry.file)) {
            out.push_back(make_finding(Severity::Error, "SIT-C08", entry.asset, "assets.lock.json",
                                       "file '" + entry.file + "' leaves the asset root"));
        }
    }
}

} // namespace

std::vector<Finding> check_set(const Set& set, const AssetLock* lock) {
    std::vector<Finding> out;
    check_limits(set, out);
    check_layers(set, out);
    check_keys(set, out);
    check_definitions(set, lock, out);
    check_stages(set, out);
    check_lock_paths(lock, out);
    return out;
}

std::vector<Finding> seal_set(Set& set, const AssetLock* lock) {
    std::vector<Finding> out = check_set(set, lock);
    set.sealed_ok = !has_errors(out);
    return out;
}

} // namespace ergo::situation
