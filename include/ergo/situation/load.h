#pragma once

/// Loading and writing a situation set.
///
///   <situation dir>/set.json  keys.json  facts.json  assets.lock.json
///                   situations/<id>.situation.json   stages/<id>.stage.json
///                   work/<id>.json                    (development notes; never read here)
///
/// Loading does not stop at an error: it returns what could be read together with the findings,
/// so a tool can show and repair a broken file. Only a set without error findings is usable().

#include "ergo/situation/check.h"
#include "ergo/situation/definition.h"
#include "ergo/situation/finding.h"
#include "ergo/situation/lock.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

/// One file of a situation dir held in memory. `path` is relative to the dir with '/' separators
/// ("set.json", "situations/harbor-night.situation.json").
struct MemoryFile {
    std::string path;
    std::string text;
};

struct LoadResult {
    std::shared_ptr<Set>       set;      // never null
    std::shared_ptr<AssetLock> lock;     // never null (empty when there is no table)
    std::vector<Finding>       findings; // parse findings followed by check_set()'s

    bool ok() const { return set && set->usable(); }
};

/// Largest file the loaders read (bigger files get SIT-C09 and are skipped).
constexpr std::size_t kMaxSetFileBytes = 1024 * 1024;

/// Read a situation dir from disk. Reads only regular files directly under `dir`, `dir/situations`
/// and `dir/stages`; nothing outside `dir` is opened.
LoadResult load_set_from_dir(const std::string& dir);
LoadResult load_set_from_memory(const std::vector<MemoryFile>& files);

/// Read the shipping pack written by export_set() (schema ergo-situation-pack-v1).
LoadResult load_pack_from_memory(std::string_view text);

/// One JSON for shipping: set, keys, the runtime fields of every definition and the resolved
/// rows of the lock. `describe`, titles, facts.json, work/ and stages/ are left out.
std::string export_set(const Set& set, const AssetLock* lock);

/// One definition as `<id>.situation.json`. Unknown members of the object it was read from are kept.
std::string to_json(const Definition& def);
/// Parse one definition. False when the text is not a JSON object; other problems are findings.
bool parse_definition(std::string_view json, Definition& out, std::vector<Finding>& findings);

/// A short stable hash of what a game would run (the pack text), for `hello.set_hash`.
std::string set_hash(const Set& set, const AssetLock* lock);

} // namespace ergo::situation
