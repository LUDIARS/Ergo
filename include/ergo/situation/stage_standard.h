#pragma once

/// The stage doors built from Ergo's own parts. A host that uses ergo_scene / ergo_cast /
/// ergo_blackboard passes these to StageHosts instead of writing its own. The go-to and asset
/// doors differ per host and have no standard implementation.
///
/// All three are non-owning: the graph, the cast scenes and the blackboard engine must outlive them.

#include "ergo/blackboard/blackboard.h"
#include "ergo/cast/scene.h"
#include "ergo/scene/scene.h"
#include "ergo/situation/stage_hosts.h"

#include <string>
#include <vector>

namespace ergo::situation {

/// Scenes and cameras on an ergo::scene::SceneGraph.
class SceneGraphStage final : public ISceneStage, public ICameraStage {
public:
    explicit SceneGraphStage(ergo::scene::SceneGraph* graph) : graph_(graph) {}

    bool mount_scene(std::unique_ptr<ergo::scene::Scene> scene, std::string& err) override;
    bool unmount_scene(const std::string& scene_id, std::string& err) override;
    bool read_camera(const std::string& scene, CameraSpec& out) const override;
    /// Writes a fly camera at `pos` looking at `target` (orbit fields are set to match).
    bool write_camera(const std::string& scene, const CameraSpec& camera, std::string& err) override;

private:
    ergo::scene::SceneGraph* graph_;
};

/// Activation on the ergo::cast::Scene objects the host registers. ergo_cast has no global list
/// of scenes, so the host decides which ones a stage may touch.
class CastStage final : public ICastStage {
public:
    /// Register a cast scene (ignored when null or when a scene of that name is registered).
    void add(ergo::cast::Scene* scene);

    std::vector<std::string> cast_scenes() const override;
    bool read_cast(const std::string& scene, CastState& out) const override;
    bool set_cast_scene(const std::string& scene, bool active, std::string& err) override;
    /// Applies to every member of that name; false when the scene has none.
    bool set_cast_actor(const std::string& scene, const std::string& actor, bool active, std::string& err) override;

private:
    ergo::cast::Scene* find(const std::string& name) const;

    std::vector<ergo::cast::Scene*> scenes_;
};

/// Variables on an ergo::blackboard::Engine. The blackboard reads a property only by its exact
/// type, so this door supports six: bool, int32_t, int64_t, float, double, std::string.
/// A key that is not registered, a property of another type, a value of the wrong kind, a
/// number that is not an integer for an integer property, or one that does not fit the type is
/// a failure (never a silent drop or truncation).
class BlackboardStage final : public IBlackboardStage {
public:
    explicit BlackboardStage(ergo::blackboard::Engine* engine) : engine_(engine) {}

    bool read_value(const std::string& key, Value& out) const override;
    bool write_value(const std::string& key, const Value& value, std::string& err) override;

private:
    ergo::blackboard::Engine* engine_;
};

} // namespace ergo::situation
