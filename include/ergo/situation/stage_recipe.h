#pragma once

/// StageRecipe - what it takes to put the world into a situation without playing up to it
/// (`<id>.stage.json`, schema ergo-situation-stage-v1). Data and JSON only; planning and applying
/// live in ergo_situation_stage (stage_plan.h / stage_director.h).

#include "ergo/situation/value.h"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

struct CameraSpec {
    std::string scene;
    double      pos[3]    = {0.0, 0.0, 0.0};
    double      target[3] = {0.0, 0.0, 0.0};
    double      fov_deg   = 50.0;
};
bool operator==(const CameraSpec& a, const CameraSpec& b);
inline bool operator!=(const CameraSpec& a, const CameraSpec& b) { return !(a == b); }

struct RecipeCast {
    std::string                 scene;          // ergo_cast scene name
    bool                        has_active = false;
    bool                        active     = false;
    std::map<std::string, bool> actors;         // actor name -> per-actor flag
};

struct StageRecipe {
    std::string                  id;            // "<situation id>/<name>" or a plain id
    std::string                  situation;
    std::string                  title;
    std::vector<std::string>     scenes;        // files relative to the scene root
    std::vector<RecipeCast>      cast;
    std::map<std::string, Value> blackboard;
    std::map<std::string, Value> facts;
    bool                         has_camera = false;
    CameraSpec                   camera;
    bool                         has_assets = false;   // false: preload every need of `situation`
    std::vector<std::string>     assets;
    std::string                  locator_json;  // "" = none; passed to the host verbatim
    bool                         pin = true;
};

/// Limits of one recipe (parse refuses beyond them).
constexpr std::size_t kMaxRecipeScenes = 32;
constexpr std::size_t kMaxRecipeCast   = 64;
constexpr std::size_t kMaxRecipeActors = 1024;
constexpr std::size_t kMaxRecipeValues = 256;
constexpr std::size_t kMaxRecipeAssets = 256;

/// Parse one recipe. Paths are kept as written; check_set() (SIT-C08) and the StageDirector
/// refuse the ones that leave their root.
bool parse_stage_recipe(std::string_view json, StageRecipe& out, std::string& err);
std::string to_json(const StageRecipe& recipe);

/// The file name of a recipe id under stages/ ('/' becomes "__"), without directory.
std::string stage_file_name(const std::string& recipe_id);

/// True for a relative path that stays inside its root: not empty, no "..", no leading '/' or
/// '\\', no drive or scheme (':'), no backslash, no control character.
bool is_contained_relative_path(std::string_view path);

/// `[a-z0-9][a-z0-9-]{0,63}`.
bool is_valid_id(std::string_view id);
/// A situation id, optionally followed by '/' and a second id.
bool is_valid_recipe_id(std::string_view id);

} // namespace ergo::situation
