// CastStage - the cast door on registered ergo::cast::Scene objects.

#include "ergo/situation/stage_standard.h"

namespace ergo::situation {

ergo::cast::Scene* CastStage::find(const std::string& name) const {
    for (ergo::cast::Scene* scene : scenes_) {
        if (scene->name() == name) return scene;
    }
    return nullptr;
}

void CastStage::add(ergo::cast::Scene* scene) {
    if (scene && !find(scene->name())) scenes_.push_back(scene);
}

std::vector<std::string> CastStage::cast_scenes() const {
    std::vector<std::string> names;
    for (const ergo::cast::Scene* scene : scenes_) names.push_back(scene->name());
    return names;
}

bool CastStage::read_cast(const std::string& scene, CastState& out) const {
    const ergo::cast::Scene* found = find(scene);
    if (!found) return false;
    const ergo::cast::SceneSnapshot snapshot = found->snapshot();
    out.has_active = true;
    out.active     = snapshot.scene_active;
    out.actors.clear();
    // Members that share a name collapse to the first one's flag.
    for (const ergo::cast::ActorEntry& entry : snapshot.entries) out.actors.emplace(entry.name, entry.active);
    return true;
}

bool CastStage::set_cast_scene(const std::string& scene, bool active, std::string& err) {
    ergo::cast::Scene* found = find(scene);
    if (!found) {
        err = "cast scene '" + scene + "' is not registered";
        return false;
    }
    if (active) found->activate();
    else found->deactivate();
    return true;
}

bool CastStage::set_cast_actor(const std::string& scene, const std::string& actor, bool active, std::string& err) {
    ergo::cast::Scene* found = find(scene);
    if (!found) {
        err = "cast scene '" + scene + "' is not registered";
        return false;
    }
    bool any = false;
    for (ergo::cast::Actor* member : found->actors()) {
        if (member->name() != actor) continue;
        any = true;
        if (active) found->activate(member);
        else found->deactivate(member);
    }
    if (!any) err = "cast scene '" + scene + "' has no actor '" + actor + "'";
    return any;
}

} // namespace ergo::situation
