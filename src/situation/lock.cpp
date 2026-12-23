#include "ergo/situation/lock.h"

#include "json_util.h"

#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

constexpr std::size_t kMaxLockBytes = 4 * 1024 * 1024;
constexpr const char* kLockFile     = "assets.lock.json";

bool state_from_string(const std::string& text, LockState& out) {
    if (text == "resolved") {
        out = LockState::Resolved;
    } else if (text == "ambiguous") {
        out = LockState::Ambiguous;
    } else if (text == "missing") {
        out = LockState::Missing;
    } else {
        return false;
    }
    return true;
}

Finding finding(Severity severity, const char* code, const std::string& asset, std::string message) {
    Finding f;
    f.severity  = severity;
    f.code      = code;
    f.situation = asset;
    f.path      = kLockFile;
    f.message   = std::move(message);
    return f;
}

} // namespace

const LockEntry* AssetLock::find(const std::string& asset) const {
    for (const LockEntry& entry : entries) {
        if (entry.asset == asset) return &entry;
    }
    return nullptr;
}

bool parse_lock(std::string_view json, AssetLock& out, std::vector<Finding>& findings) {
    jsonm::JsonValue root;
    if (!detail::parse_object(json, kMaxLockBytes, root)) {
        findings.push_back(finding(Severity::Error, "SIT-C09", "", "not a JSON object (or larger than 4 MiB)"));
        return false;
    }
    const std::string schema = detail::string_member(root, "schema");
    if (schema != "ergo-situation-assets-lock-v1") {
        findings.push_back(finding(Severity::Error, "SIT-C09", "",
                                   "schema is '" + schema + "', expected ergo-situation-assets-lock-v1"));
        return false;
    }
    const jsonm::JsonValue* entries = root.find("entries");
    if (!entries || !entries->is_array() || !entries->a) {
        findings.push_back(finding(Severity::Error, "SIT-C09", "", "entries must be a list"));
        return false;
    }
    if (entries->a->size() > kMaxLockEntries) {
        findings.push_back(finding(Severity::Error, "SIT-C09", "",
                                   "more than " + std::to_string(kMaxLockEntries) + " entries"));
        return false;
    }
    for (const jsonm::JsonValue& item : *entries->a) {
        LockEntry entry;
        entry.asset = item.is_object() ? detail::string_member(item, "asset") : std::string();
        if (entry.asset.empty() || !state_from_string(detail::string_member(item, "state"), entry.state)) {
            findings.push_back(finding(Severity::Error, "SIT-C09", entry.asset,
                                       "an entry needs an asset and a state (resolved / ambiguous / missing)"));
            continue;
        }
        if (out.find(entry.asset)) {
            findings.push_back(finding(Severity::Error, "SIT-C09", entry.asset, "the asset is listed twice"));
            continue;
        }
        entry.kind = detail::string_member(item, "kind");
        entry.file = detail::string_member(item, "file");
        entry.name = detail::string_member(item, "name");
        entry.by   = detail::string_member(item, "by");
        if (const jsonm::JsonValue* tags = item.find("tags"); tags && tags->is_array() && tags->a) {
            for (const jsonm::JsonValue& tag : *tags->a) {
                if (tag.is_string() && entry.tags.size() < 64) entry.tags.push_back(tag.s);
            }
        }
        // A `file` that leaves the asset root is kept here and reported by check_set (SIT-C08).
        out.entries.push_back(std::move(entry));
    }
    return true;
}

std::string to_json(const AssetLock& lock) {
    auto entries = jsonm::JsonValue::make_array();
    for (const LockEntry& entry : lock.entries) {
        auto item = jsonm::JsonValue::make_object();
        item.set("asset", jsonm::JsonValue::make_string(entry.asset));
        item.set("state", jsonm::JsonValue::make_string(to_string(entry.state)));
        if (!entry.kind.empty()) item.set("kind", jsonm::JsonValue::make_string(entry.kind));
        if (!entry.file.empty()) item.set("file", jsonm::JsonValue::make_string(entry.file));
        if (!entry.name.empty()) item.set("name", jsonm::JsonValue::make_string(entry.name));
        if (!entry.by.empty()) item.set("by", jsonm::JsonValue::make_string(entry.by));
        if (!entry.tags.empty()) {
            auto tags = jsonm::JsonValue::make_array();
            for (const std::string& tag : entry.tags) tags.push(jsonm::JsonValue::make_string(tag));
            item.set("tags", std::move(tags));
        }
        entries.push(std::move(item));
    }
    auto root = jsonm::JsonValue::make_object();
    root.set("schema", jsonm::JsonValue::make_string("ergo-situation-assets-lock-v1"));
    root.set("entries", std::move(entries));
    return jsonm::serialize(root);
}

const char* to_string(LockState state) {
    switch (state) {
        case LockState::Resolved:  return "resolved";
        case LockState::Ambiguous: return "ambiguous";
        case LockState::Missing:   return "missing";
    }
    return "missing";
}

} // namespace ergo::situation
