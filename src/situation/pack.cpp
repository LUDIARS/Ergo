// The shipping pack (ergo-situation-pack-v1), single-definition JSON and the set hash.

#include "ergo/situation/load.h"

#include "set_parse.h"

#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;
using detail::make_finding;

constexpr std::size_t kMaxPackBytes = 16 * 1024 * 1024;
constexpr const char* kPackPath     = "situation.pack.json";

jsonm::JsonValue pack_to_json(const Set& set, const AssetLock* lock) {
    auto root = jsonm::JsonValue::make_object();
    root.set("schema", jsonm::JsonValue::make_string("ergo-situation-pack-v1"));
    root.set("set", detail::set_object_to_json(set));
    root.set("keys", detail::keys_to_json(set));
    auto definitions = jsonm::JsonValue::make_array();
    for (const Definition& def : set.definitions) definitions.push(detail::definition_to_json(def, true));
    root.set("definitions", std::move(definitions));
    auto assets = jsonm::JsonValue::make_array();
    if (lock) {
        for (const LockEntry& entry : lock->entries) {
            if (entry.state != LockState::Resolved) continue;
            auto item = jsonm::JsonValue::make_object();
            item.set("asset", jsonm::JsonValue::make_string(entry.asset));
            if (!entry.kind.empty()) item.set("kind", jsonm::JsonValue::make_string(entry.kind));
            if (!entry.file.empty()) item.set("file", jsonm::JsonValue::make_string(entry.file));
            if (!entry.name.empty()) item.set("name", jsonm::JsonValue::make_string(entry.name));
            assets.push(std::move(item));
        }
    }
    root.set("assets", std::move(assets));
    return root;
}

void read_pack_assets(const jsonm::JsonValue* list, AssetLock& lock, std::vector<Finding>& findings) {
    if (!list) return;
    if (!list->is_array() || !list->a || list->a->size() > kMaxLockEntries) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", kPackPath, "assets must be a list"));
        return;
    }
    for (const jsonm::JsonValue& item : *list->a) {
        LockEntry entry;
        entry.asset = item.is_object() ? detail::string_member(item, "asset") : std::string();
        if (entry.asset.empty()) continue;
        entry.kind  = detail::string_member(item, "kind");
        entry.file  = detail::string_member(item, "file");
        entry.name  = detail::string_member(item, "name");
        entry.state = LockState::Resolved;
        lock.entries.push_back(std::move(entry));
    }
}

} // namespace

std::string export_set(const Set& set, const AssetLock* lock) { return jsonm::serialize(pack_to_json(set, lock)); }

LoadResult load_pack_from_memory(std::string_view text) {
    LoadResult result;
    result.set  = std::make_shared<Set>();
    result.lock = std::make_shared<AssetLock>();
    std::vector<Finding>& findings = result.findings;

    jsonm::JsonValue root;
    if (!detail::parse_object(text, kMaxPackBytes, root)) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", kPackPath,
                                        "not a JSON object (or larger than 16 MiB)"));
        return result;
    }
    const std::string schema = detail::string_member(root, "schema");
    if (schema != "ergo-situation-pack-v1") {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", kPackPath,
                                        "schema is '" + schema + "', expected ergo-situation-pack-v1"));
        return result;
    }
    if (const jsonm::JsonValue* set = root.find("set"); set && set->is_object()) {
        detail::read_set_object(*set, kPackPath, *result.set, findings);
    } else {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", kPackPath, "set is missing"));
    }
    detail::read_keys(root.find("keys"), kPackPath, *result.set, findings);
    const jsonm::JsonValue* definitions = root.find("definitions");
    if (!definitions || !definitions->is_array() || !definitions->a) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", kPackPath, "definitions must be a list"));
    } else if (definitions->a->size() > kMaxDefinitions) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", kPackPath,
                                        "more than " + std::to_string(kMaxDefinitions) + " definitions"));
    } else {
        for (const jsonm::JsonValue& item : *definitions->a) {
            Definition def;
            if (item.is_object() && detail::read_definition(item, kPackPath, def, findings)) {
                result.set->definitions.push_back(std::move(def));
            }
        }
    }
    read_pack_assets(root.find("assets"), *result.lock, findings);

    // A pack carries no facts.json and no `when`-less notes, so the tool-only warnings
    // (SIT-C04 / C07) would only be noise: keep the errors and the other warnings.
    for (Finding& finding : check_set(*result.set, result.lock.get())) {
        if (finding.code == "SIT-C04" || finding.code == "SIT-C07") continue;
        findings.push_back(std::move(finding));
    }
    result.set->sealed_ok = !has_errors(findings);
    return result;
}

std::string to_json(const Definition& def) { return jsonm::serialize(detail::definition_to_json(def, false)); }

bool parse_definition(std::string_view json, Definition& out, std::vector<Finding>& findings) {
    jsonm::JsonValue root;
    if (!detail::parse_object(json, kMaxSetFileBytes, root)) return false;
    Definition def;
    if (!detail::read_definition(root, "", def, findings)) return false;
    out = std::move(def);
    return true;
}

std::string set_hash(const Set& set, const AssetLock* lock) {
    return detail::hex64(detail::fnv1a64(export_set(set, lock)));
}

} // namespace ergo::situation
