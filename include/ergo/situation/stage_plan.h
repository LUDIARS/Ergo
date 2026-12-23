#pragma once

/// Planning a stage (target `ergo_situation_stage`): the pure functions that turn "what is set up
/// now" and "what the recipe wants" into the steps that close the gap.
///
/// STG-INV-01: plan_stage() and plan_clear() are pure. The same input gives the same steps in the
///             same order; neither touches a file, the world or the clock.
/// STG-INV-02: only scenes the stage mounted itself (StageState::scenes) are ever unmounted.

#include "ergo/situation/definition.h"
#include "ergo/situation/stage_recipe.h"
#include "ergo/situation/value.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ergo::situation {

struct MountedScene {
    std::string file;               // as written in the recipe (relative to the scene root)
    std::string scene_id;
    uint64_t    content_hash = 0;
};

struct CastState {
    bool                        has_active = false;
    bool                        active     = false;
    std::map<std::string, bool> actors;   // actor name -> per-actor flag
};

/// The values the world had before the stage first wrote them. plan_clear() restores them.
struct StageOriginals {
    std::map<std::string, CastState>  cast;
    std::map<std::string, Value>      blackboard;
    std::map<std::string, CameraSpec> cameras;   // by scene id
};

/// What the stage has set up so far.
struct StageState {
    std::vector<MountedScene>        scenes;       // mounted by the stage, in mount order
    std::map<std::string, CastState> cast;         // what the stage wrote
    std::map<std::string, Value>     blackboard;
    std::map<std::string, Value>     facts;        // fact overrides
    std::optional<CameraSpec>        camera;
    std::vector<std::string>         assets;       // abstract assets held
    std::string                      pinned_layer;
    std::string                      pinned_id;
    std::string                      locator_json; // the locator the host last went to
    StageOriginals                   original;
};

enum class StageOp : uint8_t {
    UnmountScene, MountScene, SetCastScene, SetCastActor, SetBlackboard, SetFact, ClearFact,
    SetCamera, Preload, Release, Goto, Pin, Unpin,
};

struct StageStep {
    StageOp     op = StageOp::Pin;
    std::string target;   // scene file / cast scene / blackboard key / fact / asset / layer / locator JSON
    std::string name;     // SetCastActor: actor, Pin: situation id, UnmountScene: scene id
    Value       value;    // SetBlackboard / SetFact
    bool        flag = false;   // SetCastScene / SetCastActor
    CameraSpec  camera;   // SetCamera
};
bool operator==(const StageStep& a, const StageStep& b);

struct StagePlan {
    std::vector<StageStep> prepare;   // Preload, and MountScene meaning "read and parse this scene"
    std::vector<StageStep> apply;     // world changes, applied together at one tick boundary
    std::size_t            skipped = 0;   // items of the recipe that already hold
};

/// The steps from `now` to `target`. `situation` is the definition `target.situation` names
/// (nullptr when it names none): its needs are preloaded when the recipe lists no assets, and its
/// layer is where it gets pinned.
///
/// Order of `apply`: Goto, UnmountScene (own scenes the recipe does not list, newest first),
/// MountScene (recipe order), SetCastScene, SetCastActor, SetBlackboard, ClearFact, SetFact,
/// SetCamera, Release, Unpin, Pin. Cast, blackboard and camera values a previous recipe wrote
/// stay until plan_clear(); fact overrides the new recipe does not list are cleared.
StagePlan plan_stage(const StageState& now, const StageRecipe& target, const Definition* situation);

/// The steps that undo everything in `now`: Unpin, ClearFact, SetCamera / SetBlackboard /
/// SetCastActor / SetCastScene back to StageState::original, UnmountScene (newest first), Release.
StagePlan plan_clear(const StageState& now);

const char* to_string(StageOp op);

} // namespace ergo::situation
