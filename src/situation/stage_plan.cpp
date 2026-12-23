#include "ergo/situation/stage_plan.h"

#include <algorithm>
#include <utility>

namespace ergo::situation {

namespace {

StageStep step(StageOp op, std::string target) {
    StageStep s;
    s.op     = op;
    s.target = std::move(target);
    return s;
}

bool contains(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

bool is_mounted(const StageState& now, const std::string& file) {
    return std::any_of(now.scenes.begin(), now.scenes.end(),
                       [&file](const MountedScene& scene) { return scene.file == file; });
}

/// The assets the recipe wants held: its own list, or every need of the situation. No duplicates.
std::vector<std::string> wanted_assets(const StageRecipe& target, const Definition* situation) {
    std::vector<std::string> out;
    const auto add = [&out](const std::string& asset) {
        if (!asset.empty() && !contains(out, asset)) out.push_back(asset);
    };
    if (target.has_assets) {
        for (const std::string& asset : target.assets) add(asset);
    } else if (situation) {
        for (const Need& need : situation->needs) add(need.asset);
    }
    return out;
}

void plan_scenes(const StageState& now, const StageRecipe& target, StagePlan& plan) {
    std::vector<std::string> files;   // the recipe's scenes, each once
    for (const std::string& file : target.scenes) {
        if (!contains(files, file)) files.push_back(file);
    }
    for (auto it = now.scenes.rbegin(); it != now.scenes.rend(); ++it) {
        if (contains(files, it->file)) continue;
        StageStep s = step(StageOp::UnmountScene, it->file);
        s.name      = it->scene_id;
        plan.apply.push_back(std::move(s));
    }
    for (const std::string& file : files) {
        if (is_mounted(now, file)) {
            ++plan.skipped;
            continue;
        }
        plan.prepare.push_back(step(StageOp::MountScene, file));
        plan.apply.push_back(step(StageOp::MountScene, file));
    }
}

void plan_cast(const StageState& now, const StageRecipe& target, StagePlan& plan) {
    std::vector<StageStep> actors;
    for (const RecipeCast& cast : target.cast) {
        const auto       found = now.cast.find(cast.scene);
        const CastState* held  = found == now.cast.end() ? nullptr : &found->second;
        if (cast.has_active) {
            if (held && held->has_active && held->active == cast.active) {
                ++plan.skipped;
            } else {
                StageStep s = step(StageOp::SetCastScene, cast.scene);
                s.flag      = cast.active;
                plan.apply.push_back(std::move(s));
            }
        }
        for (const auto& [actor, active] : cast.actors) {
            bool same = false;
            if (held) {
                const auto prior = held->actors.find(actor);
                same             = prior != held->actors.end() && prior->second == active;
            }
            if (same) {
                ++plan.skipped;
                continue;
            }
            StageStep s = step(StageOp::SetCastActor, cast.scene);
            s.name      = actor;
            s.flag      = active;
            actors.push_back(std::move(s));
        }
    }
    plan.apply.insert(plan.apply.end(), std::make_move_iterator(actors.begin()),
                      std::make_move_iterator(actors.end()));
}

void plan_values(const StageState& now, const StageRecipe& target, StagePlan& plan) {
    for (const auto& [key, value] : target.blackboard) {
        const auto held = now.blackboard.find(key);
        if (held != now.blackboard.end() && held->second == value) {
            ++plan.skipped;
            continue;
        }
        StageStep s = step(StageOp::SetBlackboard, key);
        s.value     = value;
        plan.apply.push_back(std::move(s));
    }
    for (const auto& held : now.facts) {
        if (target.facts.count(held.first) == 0) plan.apply.push_back(step(StageOp::ClearFact, held.first));
    }
    for (const auto& [fact, value] : target.facts) {
        const auto held = now.facts.find(fact);
        if (held != now.facts.end() && held->second == value) {
            ++plan.skipped;
            continue;
        }
        StageStep s = step(StageOp::SetFact, fact);
        s.value     = value;
        plan.apply.push_back(std::move(s));
    }
}

void plan_pin(const StageState& now, const StageRecipe& target, const Definition* situation, StagePlan& plan) {
    const bool want = target.pin && situation != nullptr;
    const bool held = !now.pinned_id.empty();
    if (want && held && now.pinned_layer == situation->layer && now.pinned_id == situation->id) {
        ++plan.skipped;
        return;
    }
    // A pin on another layer (or one the recipe does not want) is released first.
    if (held && !(want && now.pinned_layer == situation->layer)) {
        plan.apply.push_back(step(StageOp::Unpin, now.pinned_layer));
    }
    if (want) {
        StageStep s = step(StageOp::Pin, situation->layer);
        s.name      = situation->id;
        plan.apply.push_back(std::move(s));
    }
}

} // namespace

bool operator==(const StageStep& a, const StageStep& b) {
    return a.op == b.op && a.target == b.target && a.name == b.name && a.value == b.value && a.flag == b.flag &&
           a.camera == b.camera;
}

StagePlan plan_stage(const StageState& now, const StageRecipe& target, const Definition* situation) {
    StagePlan                      plan;
    const std::vector<std::string> assets = wanted_assets(target, situation);

    for (const std::string& asset : assets) {
        if (contains(now.assets, asset)) {
            ++plan.skipped;
        } else {
            plan.prepare.push_back(step(StageOp::Preload, asset));
        }
    }
    if (!target.locator_json.empty()) {
        if (target.locator_json == now.locator_json) {
            ++plan.skipped;
        } else {
            plan.apply.push_back(step(StageOp::Goto, target.locator_json));
        }
    }
    plan_scenes(now, target, plan);
    plan_cast(now, target, plan);
    plan_values(now, target, plan);
    if (target.has_camera) {
        if (now.camera && *now.camera == target.camera) {
            ++plan.skipped;
        } else {
            StageStep s = step(StageOp::SetCamera, target.camera.scene);
            s.camera    = target.camera;
            plan.apply.push_back(std::move(s));
        }
    }
    for (const std::string& asset : now.assets) {
        if (!contains(assets, asset)) plan.apply.push_back(step(StageOp::Release, asset));
    }
    plan_pin(now, target, situation, plan);
    return plan;
}

StagePlan plan_clear(const StageState& now) {
    StagePlan plan;
    if (!now.pinned_id.empty()) plan.apply.push_back(step(StageOp::Unpin, now.pinned_layer));
    for (const auto& fact : now.facts) plan.apply.push_back(step(StageOp::ClearFact, fact.first));
    for (const auto& [scene, camera] : now.original.cameras) {
        StageStep s = step(StageOp::SetCamera, scene);
        s.camera    = camera;
        plan.apply.push_back(std::move(s));
    }
    for (const auto& [key, value] : now.original.blackboard) {
        StageStep s = step(StageOp::SetBlackboard, key);
        s.value     = value;
        plan.apply.push_back(std::move(s));
    }
    std::vector<StageStep> scenes;
    for (const auto& [scene, cast] : now.original.cast) {
        for (const auto& [actor, active] : cast.actors) {
            StageStep s = step(StageOp::SetCastActor, scene);
            s.name      = actor;
            s.flag      = active;
            plan.apply.push_back(std::move(s));
        }
        if (cast.has_active) {
            StageStep s = step(StageOp::SetCastScene, scene);
            s.flag      = cast.active;
            scenes.push_back(std::move(s));
        }
    }
    plan.apply.insert(plan.apply.end(), std::make_move_iterator(scenes.begin()),
                      std::make_move_iterator(scenes.end()));
    for (auto it = now.scenes.rbegin(); it != now.scenes.rend(); ++it) {
        StageStep s = step(StageOp::UnmountScene, it->file);
        s.name      = it->scene_id;
        plan.apply.push_back(std::move(s));
    }
    for (const std::string& asset : now.assets) plan.apply.push_back(step(StageOp::Release, asset));
    return plan;
}

const char* to_string(StageOp op) {
    switch (op) {
        case StageOp::UnmountScene:  return "unmount_scene";
        case StageOp::MountScene:    return "mount_scene";
        case StageOp::SetCastScene:  return "set_cast_scene";
        case StageOp::SetCastActor:  return "set_cast_actor";
        case StageOp::SetBlackboard: return "set_blackboard";
        case StageOp::SetFact:       return "set_fact";
        case StageOp::ClearFact:     return "clear_fact";
        case StageOp::SetCamera:     return "set_camera";
        case StageOp::Preload:       return "preload";
        case StageOp::Release:       return "release";
        case StageOp::Goto:          return "goto";
        case StageOp::Pin:           return "pin";
        case StageOp::Unpin:         return "unpin";
    }
    return "pin";
}

} // namespace ergo::situation
