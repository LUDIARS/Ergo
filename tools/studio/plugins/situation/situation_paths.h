#pragma once
/// Where the situation plugin may read and write: the three folders of the open project's
/// profile ("situation": {"dir", "scenes", "assets"}). No request can name a folder; a path in
/// a request is always relative to one of these and is refused when it leaves it, lexically or
/// through a link. Spec: spec/feature/tool/situation.md.
#include "../common/workspace_profiles.h"

#include <filesystem>
#include <optional>
#include <string>

namespace ergo::studio::plugins::situation {

/// The folders of the open project. `dir` empty = the profile has no "situation".
struct SituationRoots {
    std::filesystem::path dir;      ///< the situation set (read and written)
    std::filesystem::path scenes;   ///< scene files a recipe names (listed only)
    std::filesystem::path assets;   ///< files the asset lock names (listed only)

    /// True when the profile gave a situation dir.
    bool configured() const { return !dir.empty(); }
};

/// The roots of the first profile of `set` (the open project); all empty when there is none.
SituationRoots roots_of(const ProfileSet& set);

/// `rel` under `root` as an absolute path, or nullopt when `rel` is not a contained relative
/// path ("..", absolute, drive, backslash), when a folder on the way is a link that leads out
/// of `root`, or when the target itself is a link.
std::optional<std::filesystem::path> contained_path(const std::filesystem::path& root, const std::string& rel);

/// "situations/<id>.situation.json" (relative to the situation dir).
std::string definition_file(const std::string& id);
/// "stages/<id with '/' as '__'>.stage.json" (relative to the situation dir).
std::string stage_file(const std::string& recipe_id);

} // namespace ergo::studio::plugins::situation
