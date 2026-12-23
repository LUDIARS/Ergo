// ergo_situation_stage - plan_stage / plan_clear are pure and give the smallest set of steps
// (STG-INV-01, STG-INV-02; T-4).

#include "gtest/gtest.h"

#include "ergo/situation/stage_plan.h"

#include <string>
#include <vector>

using namespace ergo::situation;

namespace {

Definition night_definition() {
    Definition def;
    def.id    = "harbor-night";
    def.layer = "place";
    def.needs.push_back({"amb", "asset:harbor-night/ambience", "sound.ambience"});
    def.needs.push_back({"lut", "asset:harbor-night/look", "look.preset"});
    return def;
}

Definition day_definition() {
    Definition def;
    def.id    = "harbor-day";
    def.layer = "place";
    def.needs.push_back({"amb", "asset:harbor-day/ambience", "sound.ambience"});
    return def;
}

StageRecipe night_recipe() {
    StageRecipe recipe;
    recipe.id        = "harbor-night/pier";
    recipe.situation = "harbor-night";
    recipe.scenes    = {"harbor.scene.json", "night_pier.scene.json"};
    RecipeCast dock;
    dock.scene      = "dock";
    dock.has_active = true;
    dock.active     = true;
    dock.actors     = {{"gull", false}, {"lamp", true}};
    recipe.cast.push_back(dock);
    recipe.blackboard = {{"clock.hour", Value::number(23)}};
    recipe.facts      = {{"area.name", Value::text("harbor")}, {"clock.hour", Value::number(23)}};
    recipe.has_camera = true;
    recipe.camera.scene = "night_pier";
    recipe.camera.pos[1] = 1.6;
    recipe.locator_json  = R"({"chapter":2})";
    return recipe;
}

StageRecipe day_recipe() {
    StageRecipe recipe;
    recipe.id        = "harbor-day/market";
    recipe.situation = "harbor-day";
    recipe.scenes    = {"harbor.scene.json", "day_market.scene.json"};
    recipe.facts     = {{"area.name", Value::text("harbor")}, {"clock.hour", Value::number(12)}};
    return recipe;
}

/// The state a director holds once it applied `recipe` in full.
StageState state_after(const StageRecipe& recipe, const Definition& def) {
    StageState state;
    for (const std::string& file : recipe.scenes) {
        state.scenes.push_back({file, file.substr(0, file.find('.')), 1});
    }
    for (const RecipeCast& cast : recipe.cast) {
        CastState held;
        held.has_active = cast.has_active;
        held.active     = cast.active;
        held.actors     = cast.actors;
        state.cast[cast.scene] = held;
    }
    state.blackboard = recipe.blackboard;
    state.facts      = recipe.facts;
    if (recipe.has_camera) state.camera = recipe.camera;
    for (const Need& need : def.needs) state.assets.push_back(need.asset);
    state.pinned_layer = def.layer;
    state.pinned_id    = def.id;
    state.locator_json = recipe.locator_json;
    return state;
}

std::string ops(const std::vector<StageStep>& steps) {
    std::string out;
    for (const StageStep& s : steps) {
        out += std::string(to_string(s.op)) + "(" + s.target + (s.name.empty() ? "" : "," + s.name) + ") ";
    }
    return out;
}

bool same(const StagePlan& a, const StagePlan& b) {
    return a.prepare == b.prepare && a.apply == b.apply && a.skipped == b.skipped;
}

} // namespace

TEST(SituationStagePlan, FromNothingListsEverythingInOrder) {
    const Definition  def  = night_definition();
    const StagePlan   plan = plan_stage(StageState{}, night_recipe(), &def);
    EXPECT_EQ(ops(plan.prepare),
              "preload(asset:harbor-night/ambience) preload(asset:harbor-night/look) "
              "mount_scene(harbor.scene.json) mount_scene(night_pier.scene.json) ");
    EXPECT_EQ(ops(plan.apply),
              "goto({\"chapter\":2}) mount_scene(harbor.scene.json) mount_scene(night_pier.scene.json) "
              "set_cast_scene(dock) set_cast_actor(dock,gull) set_cast_actor(dock,lamp) "
              "set_blackboard(clock.hour) set_fact(area.name) set_fact(clock.hour) "
              "set_camera(night_pier) pin(place,harbor-night) ");
    EXPECT_EQ(plan.skipped, 0u);
    // The values ride on the steps.
    EXPECT_TRUE(plan.apply[3].flag);          // dock active
    EXPECT_FALSE(plan.apply[4].flag);         // gull off
    EXPECT_TRUE(plan.apply[6].value == Value::number(23));
    EXPECT_DOUBLE_EQ(plan.apply[9].camera.pos[1], 1.6);
}

TEST(SituationStagePlan, SameInputGivesTheSameSteps) {
    const Definition def = night_definition();
    const StageState now = state_after(day_recipe(), day_definition());
    const StagePlan  a   = plan_stage(now, night_recipe(), &def);
    const StagePlan  b   = plan_stage(now, night_recipe(), &def);
    EXPECT_TRUE(same(a, b));
    EXPECT_TRUE(same(plan_clear(now), plan_clear(now)));
}

TEST(SituationStagePlan, TheSameRecipeAgainHasNoStep) {
    const Definition def  = night_definition();
    const StageState now  = state_after(night_recipe(), def);
    const StagePlan  plan = plan_stage(now, night_recipe(), &def);
    EXPECT_TRUE(plan.prepare.empty());
    EXPECT_TRUE(plan.apply.empty());
    // 2 assets + locator + 2 scenes + cast scene + 2 actors + 1 variable + 2 facts + camera + pin
    EXPECT_EQ(plan.skipped, 13u);
}

TEST(SituationStagePlan, OnlyTheDifferenceBetweenTwoRecipes) {
    const Definition night = night_definition();
    const StageState now   = state_after(day_recipe(), day_definition());
    const StagePlan  plan  = plan_stage(now, night_recipe(), &night);
    // The common scene stays; only the night scene is read.
    EXPECT_EQ(ops(plan.prepare),
              "preload(asset:harbor-night/ambience) preload(asset:harbor-night/look) "
              "mount_scene(night_pier.scene.json) ");
    EXPECT_EQ(ops(plan.apply),
              "goto({\"chapter\":2}) unmount_scene(day_market.scene.json,day_market) "
              "mount_scene(night_pier.scene.json) "
              "set_cast_scene(dock) set_cast_actor(dock,gull) set_cast_actor(dock,lamp) "
              "set_blackboard(clock.hour) set_fact(clock.hour) set_camera(night_pier) "
              "release(asset:harbor-day/ambience) pin(place,harbor-night) ");
    // harbor.scene.json and the fact area.name already hold.
    EXPECT_EQ(plan.skipped, 2u);
}

TEST(SituationStagePlan, OnlyOwnScenesAreUnmounted) {
    // The state lists what the stage mounted; a scene the game mounted is not in it and no
    // step can name it (STG-INV-02).
    StageState now;
    now.scenes.push_back({"harbor.scene.json", "harbor", 1});
    now.scenes.push_back({"day_market.scene.json", "day_market", 2});
    now.scenes.push_back({"extra.scene.json", "extra", 3});
    StageRecipe recipe;
    recipe.id     = "only-harbor";
    recipe.scenes = {"harbor.scene.json"};
    const StagePlan plan = plan_stage(now, recipe, nullptr);
    // Newest first.
    EXPECT_EQ(ops(plan.apply), "unmount_scene(extra.scene.json,extra) unmount_scene(day_market.scene.json,day_market) ");
    for (const StageStep& s : plan.apply) {
        bool own = false;
        for (const MountedScene& scene : now.scenes) own = own || scene.scene_id == s.name;
        EXPECT_TRUE(own);
    }
}

TEST(SituationStagePlan, FactOverridesTheRecipeDoesNotListAreCleared) {
    StageState now;
    now.facts = {{"area.name", Value::text("harbor")}, {"weather.kind", Value::text("rain")}};
    StageRecipe recipe;
    recipe.id    = "plain";
    recipe.facts = {{"area.name", Value::text("market")}};
    const StagePlan plan = plan_stage(now, recipe, nullptr);
    EXPECT_EQ(ops(plan.apply), "clear_fact(weather.kind) set_fact(area.name) ");
}

TEST(SituationStagePlan, AssetsComeFromTheRecipeOrFromTheNeeds) {
    const Definition def = night_definition();
    StageRecipe      recipe;
    recipe.id        = "harbor-night/quiet";
    recipe.situation = "harbor-night";
    recipe.pin       = false;
    // No list: every need of the situation.
    EXPECT_EQ(ops(plan_stage(StageState{}, recipe, &def).prepare),
              "preload(asset:harbor-night/ambience) preload(asset:harbor-night/look) ");
    // A list (even an empty one) replaces the needs; duplicates are planned once.
    recipe.has_assets = true;
    EXPECT_TRUE(plan_stage(StageState{}, recipe, &def).prepare.empty());
    recipe.assets = {"asset:extra/a", "asset:extra/a", "asset:extra/b"};
    EXPECT_EQ(ops(plan_stage(StageState{}, recipe, &def).prepare), "preload(asset:extra/a) preload(asset:extra/b) ");
    // Without a known situation there is nothing to preload and nothing to pin.
    recipe.has_assets = false;
    const StagePlan none = plan_stage(StageState{}, recipe, nullptr);
    EXPECT_TRUE(none.prepare.empty());
    EXPECT_TRUE(none.apply.empty());
}

TEST(SituationStagePlan, PinFollowsTheRecipe) {
    const Definition night = night_definition();
    StageRecipe      recipe;
    recipe.id         = "p";
    recipe.situation  = "harbor-night";
    recipe.has_assets = true;

    StageState other;   // a pin on another layer is released first
    other.pinned_layer = "event";
    other.pinned_id    = "ferry-arrival";
    EXPECT_EQ(ops(plan_stage(other, recipe, &night).apply), "unpin(event) pin(place,harbor-night) ");

    StageState same_layer;   // the same layer is simply pinned over
    same_layer.pinned_layer = "place";
    same_layer.pinned_id    = "harbor-day";
    EXPECT_EQ(ops(plan_stage(same_layer, recipe, &night).apply), "pin(place,harbor-night) ");

    recipe.pin = false;      // the recipe wants no pin: the held one is released
    EXPECT_EQ(ops(plan_stage(same_layer, recipe, &night).apply), "unpin(place) ");
}

TEST(SituationStagePlan, ClearUndoesEverythingFromTheOriginals) {
    const Definition def = night_definition();
    StageState       now = state_after(night_recipe(), def);
    CastState before;
    before.has_active = true;
    before.active     = false;
    before.actors     = {{"gull", true}, {"lamp", false}};
    now.original.cast["dock"]              = before;
    now.original.blackboard["clock.hour"]  = Value::number(9);
    now.original.cameras["night_pier"]     = CameraSpec{};

    const StagePlan plan = plan_clear(now);
    EXPECT_TRUE(plan.prepare.empty());
    EXPECT_EQ(ops(plan.apply),
              "unpin(place) clear_fact(area.name) clear_fact(clock.hour) set_camera(night_pier) "
              "set_blackboard(clock.hour) set_cast_actor(dock,gull) set_cast_actor(dock,lamp) "
              "set_cast_scene(dock) unmount_scene(night_pier.scene.json,night_pier) "
              "unmount_scene(harbor.scene.json,harbor) release(asset:harbor-night/ambience) "
              "release(asset:harbor-night/look) ");
    EXPECT_TRUE(plan.apply[4].value == Value::number(9));
    EXPECT_TRUE(plan.apply[5].flag);     // gull back on
    EXPECT_FALSE(plan.apply[7].flag);    // dock back off

    // Nothing staged: nothing to undo.
    EXPECT_TRUE(plan_clear(StageState{}).apply.empty());
}

TEST(SituationStagePlan, ValuesOfAnEarlierRecipeStayUntilClear) {
    // The day recipe does not mention the cast or the camera the night recipe wrote: no step
    // touches them (they go back only through plan_clear).
    const Definition day  = day_definition();
    const StageState now  = state_after(night_recipe(), night_definition());
    const StagePlan  plan = plan_stage(now, day_recipe(), &day);
    for (const StageStep& s : plan.apply) {
        EXPECT_TRUE(s.op != StageOp::SetCastScene && s.op != StageOp::SetCastActor && s.op != StageOp::SetCamera &&
                    s.op != StageOp::SetBlackboard);
    }
}
