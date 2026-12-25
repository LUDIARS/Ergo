#include "ergo/situation/stage_director.h"

#include "stage_cache.h"
#include "contained_files.h"

#include <algorithm>
#include <chrono>
#include <map>
#include <optional>
#include <utility>

namespace ergo::situation {

namespace {

using Clock = std::chrono::steady_clock;

double ms_since(Clock::time_point start) {
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

/// One request on its way from "asked" to "applied".
struct Pending {
    StageRecipe recipe;
    StagePlan   plan;
    std::size_t next_prepare = 0;
    bool        prepared     = false;
    std::map<std::string, std::unique_ptr<ergo::scene::Scene>> scenes;   // by recipe file
    std::map<std::string, uint64_t>                            hashes;
    std::vector<std::string> assets;   // prepared, to be held at apply
};

} // namespace

struct StageDirector::Impl {
    Runtime&     runtime;
    Facts&       facts;
    StageHosts   hosts;
    StageRoots   roots;
    StageOptions options;
    std::shared_ptr<const AssetLock> lock;

    StageState             state;
    StagePhase             phase = StagePhase::Idle;
    StageReport            report;    // the last completed run
    StageReport            working;   // the run under way
    uint64_t               serial = 0;
    std::optional<Pending> pending;
    bool                   clear_requested = false;
    detail::SceneCache     scene_cache;
    detail::AssetCache     asset_cache;

    Impl(Runtime& r, Facts& f, StageHosts h, StageRoots ro, StageOptions o)
        : runtime(r), facts(f), hosts(h), roots(std::move(ro)), options(o) {}

    void fail(StageOp op, const std::string& target, std::string reason, bool fatal) {
        StageFailure failure;
        failure.step   = to_string(op);
        failure.target = target;
        failure.reason = std::move(reason);
        failure.fatal  = fatal;
        working.failures.push_back(std::move(failure));
    }

    void add_cost(const detail::ReadCost& cost) {
        working.files_read += cost.files_read;
        working.bytes_read += cost.bytes_read;
    }

    void finish(StagePhase next) {
        report = working;
        phase  = next;
        ++serial;
        pending.reset();
        asset_cache.evict(options.cache_bytes);
    }

    bool owns_scene(const std::string& scene_id) const {
        return std::any_of(state.scenes.begin(), state.scenes.end(),
                           [&scene_id](const MountedScene& scene) { return scene.scene_id == scene_id; });
    }

    // ---- prepare: reads and parses, never touches the world (STG-INV-04) --------------------

    bool prepare_asset(const StageStep& step) {
        const LockEntry* entry = lock ? lock->find(step.target) : nullptr;
        if (!entry || entry->state != LockState::Resolved) {
            fail(step.op, step.target, "not resolved in the asset lock", false);
            return true;
        }
        if (entry->file.empty()) {   // a real thing that is not a file: nothing to read
            pending->assets.push_back(step.target);
            return true;
        }
        std::filesystem::path path;
        std::string           err;
        detail::ReadCost      cost;
        if (!detail::resolve_under(roots.assets, entry->file, path, err) ||
            !asset_cache.get(step.target, path, entry->tags, kMaxStageAssetBytes, cost, err)) {
            fail(step.op, step.target, err, true);
            return false;
        }
        add_cost(cost);
        if (cost.reused) ++working.assets_reused;
        else ++working.assets_loaded;
        // Held from now on so preparing the next asset cannot evict it.
        asset_cache.hold(step.target);
        pending->assets.push_back(step.target);
        return true;
    }

    bool prepare_scene(const StageStep& step) {
        std::filesystem::path path;
        std::string           err;
        detail::ReadCost      cost;
        uint64_t              hash = 0;
        std::unique_ptr<ergo::scene::Scene> scene;
        if (detail::resolve_under(roots.scenes, step.target, path, err)) {
            scene = scene_cache.get(path, kMaxStageSceneBytes, hash, cost, err);
        }
        if (!scene) {
            fail(step.op, step.target, err, true);
            return false;
        }
        add_cost(cost);
        if (cost.reused) ++working.scenes_reused;
        pending->scenes[step.target] = std::move(scene);
        pending->hashes[step.target] = hash;
        return true;
    }

    /// True when everything is prepared; false when the budget ran out or a step failed
    /// (the phase tells which).
    bool prepare() {
        const Clock::time_point start = Clock::now();
        Pending&                run   = *pending;
        while (run.next_prepare < run.plan.prepare.size()) {
            const StageStep& step = run.plan.prepare[run.next_prepare++];
            const bool ok = step.op == StageOp::Preload ? prepare_asset(step) : prepare_scene(step);
            if (!ok) {
                working.prepare_ms += ms_since(start);
                release_prepared();
                finish(StagePhase::Failed);
                return false;
            }
            const bool more = run.next_prepare < run.plan.prepare.size();
            if (more && options.prepare_budget_ms > 0.0 && ms_since(start) >= options.prepare_budget_ms) {
                working.prepare_ms += ms_since(start);
                return false;   // still Preparing; continue at the next boundary
            }
        }
        working.prepare_ms += ms_since(start);
        run.prepared = true;
        phase        = StagePhase::Ready;
        return true;
    }

    /// Assets prepared for a run that will not be applied go back to "not held".
    void release_prepared() {
        if (!pending) return;
        for (const std::string& asset : pending->assets) {
            if (std::find(state.assets.begin(), state.assets.end(), asset) == state.assets.end()) {
                asset_cache.release(asset);
            }
        }
    }

    // ---- apply: the only place the world is written -----------------------------------------

    void remember_cast(const std::string& scene, const std::string* actor) {
        CastState now;
        if (!hosts.cast->read_cast(scene, now)) return;
        CastState& original = state.original.cast[scene];
        if (!actor) {
            if (!original.has_active && now.has_active) {
                original.has_active = true;
                original.active     = now.active;
            }
            return;
        }
        const auto found = now.actors.find(*actor);
        if (found != now.actors.end()) original.actors.emplace(*actor, found->second);
    }

    /// Runs one step. False only for a fatal failure (never while clearing).
    bool run_step(const StageStep& step, bool clearing) {
        std::string err;
        const auto  unsupported = [&]() {
            fail(step.op, step.target, "not supported by this host", false);
            return true;
        };
        const auto failed = [&]() {
            fail(step.op, step.target, err, !clearing);
            return clearing;
        };
        switch (step.op) {
            case StageOp::Goto:
                if (!hosts.go_to) return unsupported();
                if (!hosts.go_to->go_to(step.target, err)) return failed();
                state.locator_json = step.target;
                break;
            case StageOp::UnmountScene:
                if (!hosts.scenes) return unsupported();
                if (!hosts.scenes->unmount_scene(step.name, err)) return failed();
                state.scenes.erase(std::remove_if(state.scenes.begin(), state.scenes.end(),
                                                  [&step](const MountedScene& s) { return s.file == step.target; }),
                                   state.scenes.end());
                // Its camera went with it.
                if (state.camera && state.camera->scene == step.name) state.camera.reset();
                break;
            case StageOp::MountScene: {
                if (!hosts.scenes) return unsupported();
                std::unique_ptr<ergo::scene::Scene>* prepared = nullptr;
                if (pending) {
                    const auto found = pending->scenes.find(step.target);
                    if (found != pending->scenes.end()) prepared = &found->second;
                }
                if (!prepared || !*prepared) {
                    err = "the scene was not prepared";
                    return failed();
                }
                MountedScene mounted;
                mounted.file         = step.target;
                mounted.scene_id     = (*prepared)->id();
                mounted.content_hash = pending->hashes[step.target];
                if (!hosts.scenes->mount_scene(std::move(*prepared), err)) return failed();
                state.scenes.push_back(std::move(mounted));
                ++working.scenes_mounted;
                break;
            }
            case StageOp::SetCastScene:
                if (!hosts.cast) return unsupported();
                if (!clearing) remember_cast(step.target, nullptr);
                if (!hosts.cast->set_cast_scene(step.target, step.flag, err)) return failed();
                state.cast[step.target].has_active = true;
                state.cast[step.target].active     = step.flag;
                break;
            case StageOp::SetCastActor:
                if (!hosts.cast) return unsupported();
                if (!clearing && state.original.cast[step.target].actors.count(step.name) == 0) {
                    remember_cast(step.target, &step.name);
                }
                if (!hosts.cast->set_cast_actor(step.target, step.name, step.flag, err)) return failed();
                state.cast[step.target].actors[step.name] = step.flag;
                break;
            case StageOp::SetBlackboard: {
                if (!hosts.blackboard) return unsupported();
                Value before;
                if (!clearing && state.original.blackboard.count(step.target) == 0 &&
                    hosts.blackboard->read_value(step.target, before)) {
                    state.original.blackboard.emplace(step.target, std::move(before));
                }
                if (!hosts.blackboard->write_value(step.target, step.value, err)) return failed();
                state.blackboard[step.target] = step.value;
                break;
            }
            case StageOp::SetFact:
                if (!facts.set_override(step.target, step.value)) {
                    err = "the fact override was refused";
                    return failed();
                }
                state.facts[step.target] = step.value;
                break;
            case StageOp::ClearFact:
                facts.clear_override(step.target);
                state.facts.erase(step.target);
                break;
            case StageOp::SetCamera: {
                if (!hosts.camera) return unsupported();
                CameraSpec before;
                // A scene this stage mounted needs no restore: clearing unmounts it.
                if (!clearing && !owns_scene(step.target) && state.original.cameras.count(step.target) == 0 &&
                    hosts.camera->read_camera(step.target, before)) {
                    state.original.cameras.emplace(step.target, before);
                }
                if (!hosts.camera->write_camera(step.target, step.camera, err)) return failed();
                state.camera = step.camera;
                break;
            }
            case StageOp::Release:
                asset_cache.release(step.target);
                if (hosts.assets) hosts.assets->on_asset_released(step.target);
                state.assets.erase(std::remove(state.assets.begin(), state.assets.end(), step.target),
                                   state.assets.end());
                break;
            case StageOp::Pin:
                if (!runtime.pin(step.target, step.name)) {
                    err = "unknown layer or situation";
                    return failed();
                }
                state.pinned_layer = step.target;
                state.pinned_id    = step.name;
                break;
            case StageOp::Unpin:
                runtime.unpin(step.target);
                state.pinned_layer.clear();
                state.pinned_id.clear();
                break;
            case StageOp::Preload:
                break;   // a prepare-only step
        }
        ++working.steps;
        return true;
    }

    void apply() {
        const Clock::time_point start = Clock::now();
        // Assets first: the host builds its objects before scenes and pins refer to them.
        for (const std::string& asset : pending->assets) {
            asset_cache.hold(asset);
            state.assets.push_back(asset);
            const ergo::resource::LoadedResource* resource = asset_cache.find(asset);
            if (hosts.assets && resource) hosts.assets->on_asset_ready(asset, *resource);
            ++working.steps;
        }
        bool ok = true;
        for (const StageStep& step : pending->plan.apply) {
            // What was applied so far stays recorded in `state`, so the next request plans the
            // right difference even after a failure.
            if (!run_step(step, false)) {
                ok = false;
                break;
            }
        }
        working.apply_ms = ms_since(start);
        finish(ok ? StagePhase::Applied : StagePhase::Failed);
    }

    void clear() {
        const Clock::time_point start = Clock::now();
        working         = StageReport{};
        working.cleared = true;
        working.boundaries = 1;
        const StagePlan plan = plan_clear(state);
        for (const StageStep& step : plan.apply) run_step(step, true);
        // Whatever a failed step left behind is forgotten too: a clear always ends at "nothing staged".
        for (const std::string& asset : state.assets) asset_cache.release(asset);
        state            = StageState{};
        working.apply_ms = ms_since(start);
        finish(StagePhase::Idle);
    }
};

StageDirector::StageDirector(Runtime& runtime, Facts& facts, StageHosts hosts, StageRoots roots, StageOptions options)
    : impl_(std::make_unique<Impl>(runtime, facts, hosts, std::move(roots), options)) {}

StageDirector::~StageDirector() = default;

void StageDirector::set_lock(std::shared_ptr<const AssetLock> lock) { impl_->lock = std::move(lock); }

bool StageDirector::request(const StageRecipe& recipe, std::string& err) {
    Impl& s = *impl_;
    if (!dev_build()) {
        err = "staging is not available in this build (ERGO_SITUATION_DEV is off)";
        return false;
    }
    const Definition* situation = nullptr;
    if (!recipe.situation.empty()) {
        situation = s.runtime.set() ? s.runtime.set()->find_definition(recipe.situation) : nullptr;
        if (!situation) {
            err = "unknown situation '" + recipe.situation + "'";
            return false;
        }
    }
    for (const std::string& file : recipe.scenes) {
        if (!is_contained_relative_path(file)) {
            err = "scene file '" + file + "' leaves the scene root";
            return false;
        }
    }
    StagePlan plan = plan_stage(s.state, recipe, situation);
    for (const StageStep& step : plan.prepare) {
        if (step.op != StageOp::Preload) continue;
        const LockEntry* entry = s.lock ? s.lock->find(step.target) : nullptr;
        if (entry && !entry->file.empty() && !is_contained_relative_path(entry->file)) {
            err = "asset file '" + entry->file + "' leaves the asset root";
            return false;
        }
    }
    s.release_prepared();
    s.pending.emplace();
    s.pending->recipe = recipe;
    s.pending->plan   = std::move(plan);
    s.clear_requested = false;
    s.phase           = StagePhase::Preparing;
    s.working           = StageReport{};
    s.working.recipe_id = recipe.id;
    s.working.skipped   = s.pending->plan.skipped;
    return true;
}

void StageDirector::request_clear() {
    if (!dev_build()) return;
    impl_->release_prepared();
    impl_->pending.reset();
    impl_->clear_requested = true;
}

void StageDirector::tick_boundary() {
    Impl& s = *impl_;
    if (!dev_build()) return;
    if (s.clear_requested) {
        s.clear_requested = false;
        s.clear();
        return;
    }
    if (!s.pending) return;
    ++s.working.boundaries;
    if (!s.pending->prepared && !s.prepare()) return;
    s.apply();
}

StagePhase StageDirector::phase() const { return impl_->phase; }

const StageReport& StageDirector::last_report() const { return impl_->report; }

uint64_t StageDirector::report_serial() const { return impl_->serial; }

const StageState& StageDirector::state() const { return impl_->state; }

bool StageDirector::supports_goto() const { return impl_->hosts.go_to != nullptr; }

StageRecipe StageDirector::capture(const std::string& id, const std::string& situation) const {
    const Impl& s = *impl_;
    StageRecipe recipe;
    recipe.id        = id;
    recipe.situation = situation.empty() ? s.state.pinned_id : situation;
    recipe.pin       = true;
    for (const MountedScene& scene : s.state.scenes) recipe.scenes.push_back(scene.file);
    if (s.hosts.cast) {
        for (const std::string& name : s.hosts.cast->cast_scenes()) {
            CastState now;
            if (!s.hosts.cast->read_cast(name, now)) continue;
            RecipeCast cast;
            cast.scene      = name;
            cast.has_active = now.has_active;
            cast.active     = now.active;
            cast.actors     = std::move(now.actors);
            recipe.cast.push_back(std::move(cast));
        }
    }
    if (s.hosts.blackboard && s.runtime.set()) {
        for (const FactDef& fact : s.runtime.set()->facts) {
            if (fact.source != "blackboard" || fact.ref.empty()) continue;
            Value value;
            if (s.hosts.blackboard->read_value(fact.ref, value)) recipe.blackboard[fact.ref] = std::move(value);
        }
    }
    recipe.facts = s.facts.overrides();
    if (s.hosts.camera) {
        // The camera the stage last set, else the first scene it mounted.
        std::string scene = s.state.camera ? s.state.camera->scene : std::string();
        if (scene.empty() && !s.state.scenes.empty()) scene = s.state.scenes.front().scene_id;
        CameraSpec camera;
        if (!scene.empty() && s.hosts.camera->read_camera(scene, camera)) {
            recipe.has_camera = true;
            recipe.camera     = std::move(camera);
        }
    }
    if (!s.state.assets.empty()) {
        recipe.has_assets = true;
        recipe.assets     = s.state.assets;
    }
    recipe.locator_json = s.state.locator_json;
    return recipe;
}

} // namespace ergo::situation
