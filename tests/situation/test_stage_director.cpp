// ergo_situation_stage - StageDirector on the standard doors, with real files in a temporary
// folder: reuse, the smallest change, restore, containment (STG-INV-02 .. 07; T-3 .. T-7).

#include "gtest/gtest.h"

#include "ergo/blackboard/blackboard.h"
#include "ergo/situation/load.h"
#include "ergo/situation/stage_director.h"
#include "ergo/situation/stage_standard.h"
#include "harbor_fixture.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

using namespace ergo::situation;
namespace fs = std::filesystem;

namespace {

const char* kAmbienceNight = "asset:harbor-night/ambience";
const char* kAmbienceDay   = "asset:harbor-day/ambience";

void write_file(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::string scene_json(const std::string& id, const std::string& actor) {
    return "{\"version\":1,\"id\":\"" + id + "\",\"actors\":[{\"id\":\"" + actor + "\"}]}";
}

struct AssetLog final : IAssetStage {
    std::vector<std::string> ready;
    std::vector<std::string> released;
    std::size_t              bytes = 0;

    void on_asset_ready(const std::string& asset, const ergo::resource::LoadedResource& res) override {
        ready.push_back(asset);
        bytes += res.bytes.size();
    }
    void on_asset_released(const std::string& asset) override { released.push_back(asset); }
};

struct GotoLog final : IGotoStage {
    std::vector<std::string> seen;
    bool go_to(const std::string& locator_json, std::string&) override {
        seen.push_back(locator_json);
        return true;
    }
};

/// A small world: a scene graph, one cast scene "dock" (lamp off, gull on, scene inactive), the
/// variable clock.hour = 9, the harbor set, and a folder with three scenes and two asset files.
struct World {
    fs::path                     root;
    LoadResult                   loaded;
    std::shared_ptr<AssetLock>   lock = std::make_shared<AssetLock>();
    Facts                        facts;
    std::unique_ptr<Runtime>     runtime;
    ergo::scene::SceneGraph      graph;
    ergo::actor::Actor           lamp{"lamp"};
    ergo::actor::Actor           gull{"gull"};
    ergo::cast::Scene            dock{"dock"};
    ergo::blackboard::Property<double> hour{9.0};
    SceneGraphStage              scene_door{&graph};
    CastStage                    cast_door;
    BlackboardStage              blackboard_door{&ergo::blackboard::Engine::instance()};
    AssetLog                     assets;
    std::unique_ptr<StageDirector> director;

    explicit World(StageOptions options = {}, bool with_camera = true) {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::temp_directory_path() / ("ergo_situation_stage_" + std::to_string(stamp));
        write_file(root / "scenes" / "harbor.scene.json", scene_json("harbor", "quay"));
        write_file(root / "scenes" / "day_market.scene.json", scene_json("day_market", "stall"));
        write_file(root / "scenes" / "night_pier.scene.json", scene_json("night_pier", "bollard"));
        write_file(root / "assets" / "audio" / "harbor_night_loop.bin", std::string(4096, 'n'));
        write_file(root / "assets" / "audio" / "harbor_day_loop.bin", std::string(2048, 'd'));
        write_file(root / "outside.bin", "must never be read");

        loaded = harbor::load();
        lock->entries.push_back({kAmbienceNight, "sound.ambience", LockState::Resolved,
                                 "audio/harbor_night_loop.bin", "", {"harbor", "night"}, "human"});
        lock->entries.push_back({kAmbienceDay, "sound.ambience", LockState::Resolved,
                                 "audio/harbor_day_loop.bin", "", {}, "human"});
        lock->entries.push_back({"asset:harbor-night/music", "sound.music", LockState::Resolved, "",
                                 "state:harbor_calm", {}, "human"});
        lock->entries.push_back({"asset:harbor-night/look", "look.preset", LockState::Missing, "", "", {}, ""});
        runtime = std::make_unique<Runtime>(loaded.set, lock);

        dock.add(&lamp, false);
        dock.add(&gull, true);
        dock.deactivate();
        cast_door.add(&dock);
        ergo::blackboard::Engine::instance().register_property("clock.hour", &hour);

        StageHosts hosts;
        hosts.scenes     = &scene_door;
        hosts.cast       = &cast_door;
        hosts.blackboard = &blackboard_door;
        hosts.camera     = with_camera ? &scene_door : nullptr;
        hosts.assets     = &assets;
        StageRoots roots;
        roots.scenes = (root / "scenes").u8string();
        roots.assets = (root / "assets").u8string();
        director     = std::make_unique<StageDirector>(*runtime, facts, hosts, roots, options);
        director->set_lock(lock);
    }

    ~World() {
        director.reset();
        ergo::blackboard::Engine::instance().unregister("clock.hour");
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    bool actor_flag(const std::string& name) const {
        for (const ergo::cast::ActorEntry& entry : dock.snapshot().entries) {
            if (entry.name == name) return entry.active;
        }
        return false;
    }

    std::string active(const std::string& layer) const {
        for (const LayerSnapshot& item : runtime->snapshot().layers) {
            if (item.layer == layer) return item.active;
        }
        return "?";
    }

    /// Request and run one tick boundary.
    bool stage(const StageRecipe& recipe) {
        std::string err;
        if (!director->request(recipe, err)) return false;
        director->tick_boundary();
        return true;
    }
};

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
    recipe.camera.scene     = "night_pier";
    recipe.camera.pos[1]    = 1.6;
    recipe.camera.pos[2]    = -4.0;
    recipe.camera.target[1] = 1.2;
    return recipe;
}

StageRecipe day_recipe() {
    StageRecipe recipe;
    recipe.id         = "harbor-day/market";
    recipe.situation  = "harbor-day";
    recipe.scenes     = {"harbor.scene.json", "day_market.scene.json"};
    recipe.facts      = {{"area.name", Value::text("harbor")}, {"clock.hour", Value::number(12)}};
    recipe.has_assets = true;
    recipe.assets     = {kAmbienceDay};
    return recipe;
}

bool has_failure(const StageReport& report, const std::string& target, bool fatal) {
    for (const StageFailure& failure : report.failures) {
        if (failure.target == target && failure.fatal == fatal) return true;
    }
    return false;
}

} // namespace

TEST(SituationStageDirector, AShippingBuildDoesNothing) {
    World       world;
    std::string err;
    if (dev_build()) {
        EXPECT_TRUE(world.director->request(night_recipe(), err));
        return;
    }
    // STG-INV-07 / T-7.
    EXPECT_FALSE(world.director->request(night_recipe(), err));
    EXPECT_FALSE(err.empty());
    world.director->tick_boundary();
    world.director->request_clear();
    world.director->tick_boundary();
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_TRUE(world.director->phase() == StagePhase::Idle);
    EXPECT_EQ(world.director->report_serial(), 0u);
    EXPECT_FALSE(world.facts.set_override("area.name", Value::text("harbor")));
    EXPECT_DOUBLE_EQ(world.hour.get(), 9.0);
}

TEST(SituationStageDirector, TheWorldChangesOnlyAtTheTickBoundary) {
    if (!dev_build()) return;
    World       world;
    std::string err;
    ASSERT_TRUE(world.director->request(night_recipe(), err));
    // STG-INV-04: requested, nothing read into the world yet.
    EXPECT_TRUE(world.director->phase() == StagePhase::Preparing);
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_FALSE(world.dock.active());
    EXPECT_DOUBLE_EQ(world.hour.get(), 9.0);
    EXPECT_TRUE(world.facts.overrides().empty());
    EXPECT_TRUE(world.assets.ready.empty());
    EXPECT_EQ(world.director->report_serial(), 0u);

    world.director->tick_boundary();
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
    EXPECT_EQ(world.director->report_serial(), 1u);
    EXPECT_TRUE(world.graph.is_mounted("harbor"));
    EXPECT_TRUE(world.graph.is_mounted("night_pier"));
    EXPECT_TRUE(world.dock.active());
    EXPECT_TRUE(world.actor_flag("lamp"));
    EXPECT_FALSE(world.actor_flag("gull"));
    EXPECT_DOUBLE_EQ(world.hour.get(), 23.0);
    EXPECT_TRUE(world.facts.is_overridden("clock.hour"));
    ASSERT_EQ(world.assets.ready.size(), 1u);
    EXPECT_EQ(world.assets.ready[0], kAmbienceNight);
    EXPECT_EQ(world.assets.bytes, 4096u);

    CameraSpec camera;
    ASSERT_TRUE(world.scene_door.read_camera("night_pier", camera));
    EXPECT_NEAR(camera.pos[2], -4.0, 1e-5);
    EXPECT_NEAR(camera.target[1], 1.2, 1e-5);

    // The situation is pinned and the fact overrides agree with it.
    world.runtime->tick(world.facts, 16);
    EXPECT_EQ(world.active("place"), "harbor-night");
}

TEST(SituationStageDirector, TheSameRecipeAgainReadsNothing) {
    if (!dev_build()) return;
    World world;
    ASSERT_TRUE(world.stage(night_recipe()));
    const StageReport first = world.director->last_report();
    EXPECT_EQ(first.recipe_id, "harbor-night/pier");
    EXPECT_TRUE(first.failures.empty());
    EXPECT_EQ(first.scenes_mounted, 2u);
    EXPECT_EQ(first.scenes_reused, 0u);
    EXPECT_EQ(first.assets_loaded, 1u);
    EXPECT_EQ(first.files_read, 3u);                 // two scenes and one asset
    EXPECT_GT(first.bytes_read, 4096u);
    EXPECT_GT(first.steps, 0u);
    EXPECT_EQ(first.skipped, 0u);
    EXPECT_EQ(first.boundaries, 1u);

    // STG-INV-05 / T-3.
    ASSERT_TRUE(world.stage(night_recipe()));
    const StageReport second = world.director->last_report();
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
    EXPECT_EQ(world.director->report_serial(), 2u);
    EXPECT_TRUE(second.failures.empty());
    EXPECT_EQ(second.files_read, 0u);
    EXPECT_EQ(second.bytes_read, 0u);
    EXPECT_EQ(second.steps, 0u);
    EXPECT_EQ(second.scenes_mounted, 0u);
    EXPECT_EQ(second.assets_loaded, 0u);
    // 1 asset + 2 scenes + cast scene + 2 actors + 1 variable + 2 facts + camera + pin
    EXPECT_EQ(second.skipped, 11u);
    EXPECT_EQ(world.graph.scene_count(), 2u);
    EXPECT_EQ(world.assets.ready.size(), 1u);        // not handed to the host a second time
}

TEST(SituationStageDirector, SwitchingKeepsTheCommonSceneAndReusesWhatWasRead) {
    if (!dev_build()) return;
    World world;
    ASSERT_TRUE(world.stage(night_recipe()));
    ASSERT_TRUE(world.stage(day_recipe()));
    const StageReport to_day = world.director->last_report();
    EXPECT_TRUE(to_day.failures.empty());
    // T-4: the common scene "harbor" is neither unmounted nor read again.
    EXPECT_EQ(to_day.scenes_mounted, 1u);
    EXPECT_EQ(to_day.files_read, 2u);                // the day scene and the day asset
    EXPECT_TRUE(world.graph.is_mounted("harbor"));
    EXPECT_TRUE(world.graph.is_mounted("day_market"));
    EXPECT_FALSE(world.graph.is_mounted("night_pier"));
    ASSERT_EQ(world.assets.released.size(), 1u);
    EXPECT_EQ(world.assets.released[0], kAmbienceNight);
    world.runtime->tick(world.facts, 16);
    EXPECT_EQ(world.active("place"), "harbor-day");
    // Cast and variables the night recipe wrote stay until the stage is cleared.
    EXPECT_TRUE(world.dock.active());
    EXPECT_DOUBLE_EQ(world.hour.get(), 23.0);

    // Back to the night: the parsed scene and the loaded bytes come from the caches.
    ASSERT_TRUE(world.stage(night_recipe()));
    const StageReport back = world.director->last_report();
    EXPECT_TRUE(back.failures.empty());
    EXPECT_EQ(back.scenes_mounted, 1u);
    EXPECT_EQ(back.scenes_reused, 1u);
    EXPECT_EQ(back.assets_reused, 1u);
    EXPECT_EQ(back.assets_loaded, 0u);
    EXPECT_EQ(back.files_read, 0u);
    EXPECT_TRUE(world.graph.is_mounted("night_pier"));
    EXPECT_FALSE(world.graph.is_mounted("day_market"));
}

TEST(SituationStageDirector, OnlyScenesTheStageMountedAreUnmounted) {
    if (!dev_build()) return;
    World world;
    // The game's own scene, mounted before any stage.
    ASSERT_TRUE(world.graph.mount(ergo::scene::Scene::load_json(scene_json("game_ui", "cursor"))));
    ASSERT_TRUE(world.stage(night_recipe()));
    EXPECT_EQ(world.graph.scene_count(), 3u);
    ASSERT_TRUE(world.stage(day_recipe()));
    EXPECT_TRUE(world.graph.is_mounted("game_ui"));
    world.director->request_clear();
    world.director->tick_boundary();
    // STG-INV-02.
    EXPECT_EQ(world.graph.scene_count(), 1u);
    EXPECT_TRUE(world.graph.is_mounted("game_ui"));
}

TEST(SituationStageDirector, ClearPutsTheWorldBack) {
    if (!dev_build()) return;
    World world;
    ASSERT_TRUE(world.stage(night_recipe()));
    ASSERT_TRUE(world.stage(day_recipe()));
    world.director->request_clear();
    EXPECT_TRUE(world.graph.is_mounted("harbor"));   // not before the boundary
    world.director->tick_boundary();

    // STG-INV-06 / T-5.
    EXPECT_TRUE(world.director->phase() == StagePhase::Idle);
    EXPECT_TRUE(world.director->last_report().cleared);
    EXPECT_TRUE(world.director->last_report().failures.empty());
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_FALSE(world.dock.active());
    EXPECT_FALSE(world.actor_flag("lamp"));
    EXPECT_TRUE(world.actor_flag("gull"));
    EXPECT_DOUBLE_EQ(world.hour.get(), 9.0);
    EXPECT_TRUE(world.facts.overrides().empty());
    EXPECT_TRUE(world.director->state().scenes.empty());
    EXPECT_TRUE(world.director->state().assets.empty());
    EXPECT_TRUE(world.director->state().pinned_id.empty());
    EXPECT_EQ(world.assets.released.size(), 2u);     // night at the switch, day at the clear

    // Nothing is pinned any more: the facts decide (and there are none).
    world.runtime->tick(world.facts, 16);
    world.runtime->tick(world.facts, 16);
    EXPECT_EQ(world.active("place"), "");

    // A clear with nothing staged is harmless.
    world.director->request_clear();
    world.director->tick_boundary();
    EXPECT_EQ(world.graph.scene_count(), 0u);
}

TEST(SituationStageDirector, PathsThatLeaveARootAreRefused) {
    if (!dev_build()) return;
    World       world;
    std::string err;
    // STG-INV-03 / T-6: refused at the request, before anything is read.
    StageRecipe outside = night_recipe();
    outside.scenes      = {"../outside.bin"};
    EXPECT_FALSE(world.director->request(outside, err));
    EXPECT_FALSE(err.empty());
    outside.scenes = {(world.root / "outside.bin").u8string()};
    EXPECT_FALSE(world.director->request(outside, err));

    world.lock->entries.push_back({"asset:harbor/outside", "sound.se", LockState::Resolved, "../outside.bin", "",
                                   {}, "human"});
    StageRecipe asset   = day_recipe();
    asset.assets        = {"asset:harbor/outside"};
    EXPECT_FALSE(world.director->request(asset, err));

    EXPECT_EQ(world.director->report_serial(), 0u);
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_TRUE(world.assets.ready.empty());
}

TEST(SituationStageDirector, AMissingSceneFileStopsTheRunBeforeTheWorldIsTouched) {
    if (!dev_build()) return;
    World       world;
    StageRecipe recipe = night_recipe();
    recipe.scenes      = {"harbor.scene.json", "no_such.scene.json"};
    ASSERT_TRUE(world.stage(recipe));
    EXPECT_TRUE(world.director->phase() == StagePhase::Failed);
    EXPECT_TRUE(has_failure(world.director->last_report(), "no_such.scene.json", true));
    // Preparing failed, so nothing was applied.
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_DOUBLE_EQ(world.hour.get(), 9.0);
    EXPECT_TRUE(world.facts.overrides().empty());
    EXPECT_TRUE(world.assets.ready.empty());
    EXPECT_TRUE(world.director->state().assets.empty());

    // A file that is not a scene document.
    write_file(world.root / "scenes" / "broken.scene.json", "{ not a scene");
    recipe.scenes = {"broken.scene.json"};
    ASSERT_TRUE(world.stage(recipe));
    EXPECT_TRUE(world.director->phase() == StagePhase::Failed);
    EXPECT_TRUE(has_failure(world.director->last_report(), "broken.scene.json", true));

    // The next good request works.
    ASSERT_TRUE(world.stage(night_recipe()));
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
}

TEST(SituationStageDirector, UnknownSituationAndUnresolvedAssets) {
    if (!dev_build()) return;
    World       world;
    std::string err;
    StageRecipe unknown = night_recipe();
    unknown.situation   = "nowhere";
    EXPECT_FALSE(world.director->request(unknown, err));

    // An asset the lock has not resolved is reported and the rest still applies; an asset that
    // is a name instead of a file is held without reading anything.
    StageRecipe recipe = night_recipe();
    recipe.has_assets  = true;
    recipe.assets      = {"asset:harbor-night/look", "asset:harbor-night/music", "asset:harbor-night/unlisted"};
    ASSERT_TRUE(world.stage(recipe));
    const StageReport& report = world.director->last_report();
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
    EXPECT_TRUE(has_failure(report, "asset:harbor-night/look", false));
    EXPECT_TRUE(has_failure(report, "asset:harbor-night/unlisted", false));
    EXPECT_EQ(report.failures.size(), 2u);
    EXPECT_EQ(report.assets_loaded, 0u);
    EXPECT_EQ(report.files_read, 2u);   // the two scenes
    ASSERT_EQ(world.director->state().assets.size(), 1u);
    EXPECT_EQ(world.director->state().assets[0], "asset:harbor-night/music");
    EXPECT_TRUE(world.graph.is_mounted("night_pier"));
}

TEST(SituationStageDirector, AMissingDoorIsReportedAndTheRestApplies) {
    if (!dev_build()) return;
    World world(StageOptions{}, /*with_camera=*/false);
    StageRecipe recipe  = night_recipe();
    recipe.locator_json = R"({"chapter":2})";
    ASSERT_TRUE(world.stage(recipe));
    const StageReport& report = world.director->last_report();
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
    EXPECT_FALSE(world.director->supports_goto());
    EXPECT_EQ(report.failures.size(), 2u);           // the go-to and the camera
    EXPECT_TRUE(has_failure(report, "night_pier", false));
    EXPECT_TRUE(has_failure(report, R"({"chapter":2})", false));
    EXPECT_TRUE(world.graph.is_mounted("night_pier"));
    EXPECT_DOUBLE_EQ(world.hour.get(), 23.0);
}

TEST(SituationStageDirector, AVariableOfAnotherKindStopsTheRunAndClearStillRestores) {
    if (!dev_build()) return;
    World       world;
    StageRecipe recipe = night_recipe();
    recipe.blackboard  = {{"clock.hour", Value::text("late")}};   // the property is a double
    ASSERT_TRUE(world.stage(recipe));
    EXPECT_TRUE(world.director->phase() == StagePhase::Failed);
    EXPECT_TRUE(has_failure(world.director->last_report(), "clock.hour", true));
    EXPECT_DOUBLE_EQ(world.hour.get(), 9.0);
    // What was applied before the failure is known to the director ...
    EXPECT_EQ(world.director->state().scenes.size(), 2u);
    // ... so a clear undoes it.
    world.director->request_clear();
    world.director->tick_boundary();
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_FALSE(world.dock.active());
    EXPECT_TRUE(world.actor_flag("gull"));
}

TEST(SituationStageDirector, APrepareBudgetSpreadsTheReadingOverBoundaries) {
    if (!dev_build()) return;
    StageOptions options;
    options.prepare_budget_ms = 1.0e-9;   // every prepare step uses the budget up
    World       world(options);
    std::string err;
    ASSERT_TRUE(world.director->request(night_recipe(), err));
    world.director->tick_boundary();
    // One of three prepare steps done: still preparing, the world untouched.
    EXPECT_TRUE(world.director->phase() == StagePhase::Preparing);
    EXPECT_EQ(world.graph.scene_count(), 0u);
    EXPECT_DOUBLE_EQ(world.hour.get(), 9.0);
    for (int i = 0; i < 8 && world.director->phase() == StagePhase::Preparing; ++i) world.director->tick_boundary();
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
    EXPECT_EQ(world.director->last_report().boundaries, 3u);
    EXPECT_EQ(world.graph.scene_count(), 2u);        // applied in one boundary, all together

    // A request that replaces one still preparing: the first is dropped whole.
    ASSERT_TRUE(world.director->request(day_recipe(), err));
    world.director->tick_boundary();
    ASSERT_TRUE(world.director->phase() == StagePhase::Preparing);
    ASSERT_TRUE(world.director->request(night_recipe(), err));
    world.director->tick_boundary();
    EXPECT_TRUE(world.director->phase() == StagePhase::Applied);
    EXPECT_FALSE(world.graph.is_mounted("day_market"));
    EXPECT_EQ(world.director->last_report().steps, 0u);
}

TEST(SituationStageDirector, TheCacheDropsWhatNoRecipeHoldsBeyondItsBudget) {
    if (!dev_build()) return;
    StageOptions options;
    options.cache_bytes = 1;   // nothing unheld may stay
    World world(options);
    ASSERT_TRUE(world.stage(night_recipe()));
    EXPECT_EQ(world.director->last_report().assets_loaded, 1u);   // held: kept although over budget
    ASSERT_TRUE(world.stage(night_recipe()));
    EXPECT_EQ(world.director->last_report().files_read, 0u);
    ASSERT_TRUE(world.stage(day_recipe()));                       // releases the night asset: dropped
    ASSERT_TRUE(world.stage(night_recipe()));
    EXPECT_EQ(world.director->last_report().assets_loaded, 1u);   // read again
    EXPECT_EQ(world.director->last_report().assets_reused, 0u);
}

TEST(SituationStageDirector, AChangedAssetFileIsReadAgain) {
    if (!dev_build()) return;
    World world;
    ASSERT_TRUE(world.stage(night_recipe()));
    ASSERT_TRUE(world.stage(day_recipe()));
    // Another size, so the change shows even when the clock of the file system is coarse.
    write_file(world.root / "assets" / "audio" / "harbor_night_loop.bin", std::string(5000, 'm'));
    ASSERT_TRUE(world.stage(night_recipe()));
    EXPECT_EQ(world.director->last_report().assets_loaded, 1u);
    EXPECT_EQ(world.director->last_report().assets_reused, 0u);
}

TEST(SituationStageDirector, CaptureWritesTheStagedWorldAsARecipe) {
    if (!dev_build()) return;
    World world;
    ASSERT_TRUE(world.stage(night_recipe()));
    const StageRecipe captured = world.director->capture("harbor-night/captured", "");
    EXPECT_EQ(captured.id, "harbor-night/captured");
    EXPECT_EQ(captured.situation, "harbor-night");   // from the pin
    ASSERT_EQ(captured.scenes.size(), 2u);
    EXPECT_EQ(captured.scenes[1], "night_pier.scene.json");
    ASSERT_EQ(captured.cast.size(), 1u);
    EXPECT_EQ(captured.cast[0].scene, "dock");
    EXPECT_TRUE(captured.cast[0].active);
    EXPECT_TRUE(captured.cast[0].actors.at("lamp"));
    EXPECT_FALSE(captured.cast[0].actors.at("gull"));
    // facts.json names clock.hour as a blackboard fact.
    ASSERT_EQ(captured.blackboard.count("clock.hour"), 1u);
    EXPECT_TRUE(captured.blackboard.at("clock.hour") == Value::number(23));
    EXPECT_EQ(captured.facts.size(), 2u);
    EXPECT_TRUE(captured.has_camera);
    EXPECT_EQ(captured.camera.scene, "night_pier");
    // The scene keeps the camera as floats; the recipe gets the numbers that were staged
    // (1.6, not 1.600000023841858).
    EXPECT_EQ(captured.camera.pos[0], 0.0);
    EXPECT_EQ(captured.camera.pos[1], 1.6);
    EXPECT_EQ(captured.camera.pos[2], -4.0);
    EXPECT_EQ(captured.camera.target[1], 1.2);
    EXPECT_EQ(captured.camera.fov_deg, night_recipe().camera.fov_deg);
    ASSERT_EQ(captured.assets.size(), 1u);
    EXPECT_EQ(captured.assets[0], kAmbienceNight);

    // The captured recipe parses back and stages to the same place: nothing left to do.
    StageRecipe again;
    std::string err;
    ASSERT_TRUE(parse_stage_recipe(to_json(captured), again, err));
    ASSERT_TRUE(world.stage(again));
    EXPECT_EQ(world.director->last_report().files_read, 0u);
    EXPECT_EQ(world.director->last_report().scenes_mounted, 0u);
}

TEST(SituationStageDirector, TheGotoDoorGetsTheLocatorOnce) {
    if (!dev_build()) return;
    World   world;
    GotoLog log;
    StageHosts hosts;
    hosts.scenes = &world.scene_door;
    hosts.go_to  = &log;
    StageRoots roots;
    roots.scenes = (world.root / "scenes").u8string();
    roots.assets = (world.root / "assets").u8string();
    StageDirector director(*world.runtime, world.facts, hosts, roots);
    EXPECT_TRUE(director.supports_goto());

    StageRecipe recipe;
    recipe.id           = "chapter-two";
    recipe.scenes       = {"harbor.scene.json"};
    recipe.locator_json = R"({"chapter":2})";
    std::string err;
    ASSERT_TRUE(director.request(recipe, err));
    director.tick_boundary();
    ASSERT_TRUE(director.request(recipe, err));
    director.tick_boundary();
    ASSERT_EQ(log.seen.size(), 1u);
    EXPECT_EQ(log.seen[0], R"({"chapter":2})");
    director.request_clear();
    director.tick_boundary();
    EXPECT_EQ(world.graph.scene_count(), 0u);
}

TEST(SituationStageDirector, TheReportIsJson) {
    if (!dev_build()) return;
    World world;
    ASSERT_TRUE(world.stage(night_recipe()));
    const std::string json = to_json(world.director->last_report());
    EXPECT_TRUE(json.find("\"recipe\":\"harbor-night/pier\"") != std::string::npos);
    EXPECT_TRUE(json.find("\"files_read\":3") != std::string::npos);
    EXPECT_TRUE(json.find("\"failures\":[]") != std::string::npos);
    EXPECT_EQ(std::string(to_string(StagePhase::Applied)), "applied");
}
