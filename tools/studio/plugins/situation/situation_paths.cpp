#include "situation_paths.h"

#include "../common/safe_path.h"

#include "ergo/situation/stage_recipe.h"

#include <algorithm>
#include <system_error>

namespace ergo::studio::plugins::situation {
namespace fs = std::filesystem;

namespace {

/// "dir/" -> "dir" (so two spellings of one folder compare element by element).
fs::path without_trailing_separator(fs::path p) {
    if (!p.empty() && p.filename().empty() && p != p.root_path()) p = p.parent_path();
    return p;
}

/// True when every element of `root` starts `path`.
bool starts_with_path(const fs::path& path, const fs::path& root) {
    const auto ends = std::mismatch(root.begin(), root.end(), path.begin(), path.end());
    return ends.first == root.end();
}

} // namespace

SituationRoots roots_of(const ProfileSet& set) {
    SituationRoots out;
    if (set.profiles.empty()) return out;
    const SituationDirs& dirs = set.profiles.front().situation;
    out.dir    = dirs.dir;
    out.scenes = dirs.scenes;
    out.assets = dirs.assets;
    return out;
}

std::optional<fs::path> contained_path(const fs::path& root, const std::string& rel) {
    if (root.empty() || !ergo::situation::is_contained_relative_path(rel)) return std::nullopt;
    const auto target = resolve_within(root, rel);
    if (!target) return std::nullopt;
    std::error_code ec;
    // weakly_canonical follows the links of the part that exists: a folder linked to somewhere
    // else shows up here as a path outside the real root.
    const fs::path real_root = without_trailing_separator(fs::weakly_canonical(root, ec));
    if (ec) return std::nullopt;
    const fs::path real_target = without_trailing_separator(fs::weakly_canonical(*target, ec));
    if (ec || !starts_with_path(real_target, real_root)) return std::nullopt;
    if (fs::is_symlink(*target, ec)) return std::nullopt;
    return target;
}

std::string definition_file(const std::string& id) { return "situations/" + id + ".situation.json"; }

std::string stage_file(const std::string& recipe_id) {
    return "stages/" + ergo::situation::stage_file_name(recipe_id);
}

} // namespace ergo::studio::plugins::situation
