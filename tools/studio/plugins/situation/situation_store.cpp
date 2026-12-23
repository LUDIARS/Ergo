#include "situation_store.h"

#include "situation_files.h"

#include "../common/file_io.h"
#include "../common/json_parse.h"
#include "../common/json_pretty.h"

#include "ergo/situation/check.h"

#include <algorithm>
#include <system_error>
#include <utility>

namespace ergo::studio::plugins::situation {
namespace fs  = std::filesystem;
namespace sit = ergo::situation;

namespace {

constexpr const char* kPackFile = "out/situation.pack.json";

StoreAnswer refuse(int status, std::string err, std::vector<sit::Finding> findings = {}) {
    StoreAnswer out;
    out.status   = status;
    out.err      = std::move(err);
    out.findings = std::move(findings);
    return out;
}

bool same(const sit::Finding& a, const sit::Finding& b) {
    return a.code == b.code && a.situation == b.situation && a.path == b.path && a.message == b.message;
}

/// The errors of `after` a save must not cause: every error about `id`, and every error that
/// `before` did not already have. Errors that other files had before the save do not block it,
/// so a broken folder can still be repaired one file at a time.
std::vector<sit::Finding> blocking_errors(const std::vector<sit::Finding>& before,
                                          const std::vector<sit::Finding>& after, const std::string& id) {
    std::vector<sit::Finding> out;
    for (const sit::Finding& finding : after) {
        if (finding.severity != sit::Severity::Error) continue;
        const bool known = std::any_of(before.begin(), before.end(),
                                       [&finding](const sit::Finding& old) { return same(old, finding); });
        if (finding.situation == id || !known) out.push_back(finding);
    }
    return out;
}

/// `object` as the text of a file people also read: two space indent, a final newline.
std::string file_text(const JsonValue& object) { return OrderedJson::from(object).pretty() + "\n"; }

/// A copy of `object` with "schema" set to `schema` when it has none.
JsonValue with_schema(const JsonValue& object, const char* schema) {
    JsonValue out = deep_copy(object);
    if (out.find("schema") == nullptr) out.set("schema", jstr(schema));
    return out;
}

template <class Item>
void replace_or_add(std::vector<Item>& items, Item item) {
    for (Item& old : items) {
        if (old.id == item.id) {
            old = std::move(item);
            return;
        }
    }
    items.push_back(std::move(item));
}

/// Remove a file the store owns. 404 when it is not there, 400 when the path is not contained.
StoreAnswer remove_file(const SituationRoots& roots, const std::string& rel) {
    const auto path = contained_path(roots.dir, rel);
    if (!path) return refuse(400, "the path leaves the situation dir");
    std::error_code ec;
    if (!fs::is_regular_file(*path, ec)) return refuse(404, "no file " + rel);
    if (!fs::remove(*path, ec) || ec) return refuse(500, "cannot remove " + rel + ": " + ec.message());
    StoreAnswer out;
    out.file = rel;
    return out;
}

/// Write `text` to `rel` under the situation dir (the last step of every save).
StoreAnswer write_file(const SituationRoots& roots, const std::string& rel, const std::string& text,
                       std::vector<sit::Finding> findings) {
    const auto path = contained_path(roots.dir, rel);
    if (!path) return refuse(400, "the path leaves the situation dir");
    std::string err;
    if (!write_replacing(*path, text, err)) return refuse(500, err);
    StoreAnswer out;
    out.file     = rel;
    out.findings = std::move(findings);
    return out;
}

/// True when `rel` is a regular file under the situation dir.
bool has_file(const SituationRoots& roots, const std::string& rel) {
    const auto      path = contained_path(roots.dir, rel);
    std::error_code ec;
    return path && fs::is_regular_file(*path, ec);
}

} // namespace

SituationStore::SituationStore(SituationRoots roots) : roots_(std::move(roots)) {}

sit::LoadResult SituationStore::load() const { return sit::load_set_from_dir(roots_.dir.u8string()); }

StoreAnswer SituationStore::save_definition(const JsonValue& definition, bool create) {
    if (!definition.is_object()) return refuse(400, "definition must be a JSON object");
    const JsonValue            object = with_schema(definition, "ergo-situation-v1");
    sit::Definition            parsed;
    std::vector<sit::Finding>  parse_findings;
    if (!sit::parse_definition(to_json(object), parsed, parse_findings) || !sit::is_valid_id(parsed.id)) {
        return refuse(422, "the definition needs an id of the form [a-z0-9][a-z0-9-]{0,63}", parse_findings);
    }
    const std::string     id      = parsed.id;
    const std::string     rel     = definition_file(id);
    const sit::LoadResult current = load();
    const bool            known   = current.set->find_definition(id) != nullptr;
    if (known && create) return refuse(409, "a definition '" + id + "' already exists");
    if (known && !has_file(roots_, rel)) {
        return refuse(409, "definition '" + id + "' is kept in a file that is not named " + rel + "; rename it first");
    }
    sit::Set candidate = *current.set;
    replace_or_add(candidate.definitions, std::move(parsed));
    std::vector<sit::Finding> after = sit::check_set(candidate, current.lock.get());
    after.insert(after.begin(), parse_findings.begin(), parse_findings.end());
    std::vector<sit::Finding> blocking =
        blocking_errors(sit::check_set(*current.set, current.lock.get()), after, id);
    if (!blocking.empty()) return refuse(422, "the definition has errors; nothing was written", std::move(blocking));
    return write_file(roots_, rel, file_text(object), std::move(after));
}

StoreAnswer SituationStore::delete_definition(const std::string& id) {
    if (!sit::is_valid_id(id)) return refuse(400, "id must be [a-z0-9][a-z0-9-]{0,63}");
    const sit::LoadResult current = load();
    std::string           users;
    for (const sit::StageRecipe& recipe : current.set->stages) {
        if (recipe.situation == id) users += (users.empty() ? "" : ", ") + recipe.id;
    }
    if (!users.empty()) return refuse(409, "stage recipes still name '" + id + "': " + users);
    return remove_file(roots_, definition_file(id));
}

StoreAnswer SituationStore::save_stage(const JsonValue& recipe) {
    if (!recipe.is_object()) return refuse(400, "recipe must be a JSON object");
    const JsonValue  object = with_schema(recipe, "ergo-situation-stage-v1");
    sit::StageRecipe parsed;
    std::string      err;
    if (!sit::parse_stage_recipe(to_json(object), parsed, err)) return refuse(422, err);
    if (!sit::is_valid_recipe_id(parsed.id)) return refuse(422, "the recipe id must be <id> or <id>/<id>");
    const std::string     id      = parsed.id;
    const std::string     rel     = stage_file(id);
    const sit::LoadResult current = load();
    if (current.set->find_stage(id) != nullptr && !has_file(roots_, rel)) {
        return refuse(409, "recipe '" + id + "' is kept in a file that is not named " + rel + "; rename it first");
    }
    sit::Set candidate = *current.set;
    replace_or_add(candidate.stages, std::move(parsed));
    std::vector<sit::Finding> after = sit::check_set(candidate, current.lock.get());
    std::vector<sit::Finding> blocking =
        blocking_errors(sit::check_set(*current.set, current.lock.get()), after, id);
    if (!blocking.empty()) return refuse(422, "the recipe has errors; nothing was written", std::move(blocking));
    return write_file(roots_, rel, file_text(object), std::move(after));
}

StoreAnswer SituationStore::delete_stage(const std::string& id) {
    if (!sit::is_valid_recipe_id(id)) return refuse(400, "id must be <id> or <id>/<id>");
    return remove_file(roots_, stage_file(id));
}

StoreAnswer SituationStore::assign(const std::string& asset, const std::string& kind, const std::string& file,
                                   const std::string& name) {
    if (asset.empty() || asset.size() > 256) return refuse(400, "asset is missing");
    if (file.empty() == name.empty()) return refuse(400, "give either file or name");
    if (!file.empty()) {
        if (roots_.assets.empty()) return refuse(409, "the profile has no \"situation\".\"assets\" folder");
        const auto      path = contained_path(roots_.assets, file);
        std::error_code ec;
        if (!path) return refuse(400, "file must be a path under the asset root");
        if (!fs::is_regular_file(*path, ec)) return refuse(404, "no file " + file + " under the asset root");
    }
    const sit::LoadResult current = load();
    sit::AssetLock        lock    = *current.lock;
    sit::LockEntry*       entry   = nullptr;
    for (sit::LockEntry& old : lock.entries) {
        if (old.asset == asset) entry = &old;
    }
    if (entry == nullptr) {
        if (lock.entries.size() >= sit::kMaxLockEntries) return refuse(422, "the asset lock is full");
        lock.entries.emplace_back();
        entry        = &lock.entries.back();
        entry->asset = asset;
    }
    if (!kind.empty()) entry->kind = kind;
    entry->state = sit::LockState::Resolved;
    entry->file  = file;
    entry->name  = name;
    entry->by    = "human";
    const auto object = parse_json(sit::to_json(lock));
    if (!object) return refuse(500, "the asset lock could not be written");
    return write_file(roots_, "assets.lock.json", file_text(*object), sit::check_set(*current.set, &lock));
}

StoreAnswer SituationStore::export_pack() {
    const sit::LoadResult current = load();
    if (!current.ok()) {
        std::vector<sit::Finding> errors;
        for (const sit::Finding& finding : current.findings) {
            if (finding.severity == sit::Severity::Error) errors.push_back(finding);
        }
        return refuse(422, "the set has errors; nothing was exported", std::move(errors));
    }
    return write_file(roots_, kPackFile, sit::export_set(*current.set, current.lock.get()) + "\n", current.findings);
}

std::optional<JsonValue> SituationStore::read_stage(const std::string& id, std::string& err) const {
    if (!sit::is_valid_recipe_id(id)) {
        err = "id must be <id> or <id>/<id>";
        return std::nullopt;
    }
    const auto path = contained_path(roots_.dir, stage_file(id));
    if (!path) {
        err = "the path leaves the situation dir";
        return std::nullopt;
    }
    const auto text = read_text_file(*path, err);
    if (!text) return std::nullopt;
    auto             object = parse_json(*text);
    sit::StageRecipe parsed;
    if (!object || !object->is_object() || !sit::parse_stage_recipe(*text, parsed, err)) {
        if (err.empty()) err = "the recipe file is not a JSON object";
        return std::nullopt;
    }
    return object;
}

} // namespace ergo::studio::plugins::situation
