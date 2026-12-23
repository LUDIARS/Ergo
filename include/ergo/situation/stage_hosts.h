#pragma once

/// The doors through which a stage touches the world, one thin interface per role. A host
/// implements the ones it has and leaves the rest null: a step that needs a missing door is
/// reported as "not supported" and the other steps still apply.
///
/// Contract for every implementation: a `bool` function returns false and fills `err` when it
/// did nothing; it never applies half of a change. The read functions return false when the
/// thing does not exist. None of them may call back into the StageDirector.

#include "ergo/resource/loader.h"
#include "ergo/scene/scene.h"
#include "ergo/situation/stage_plan.h"
#include "ergo/situation/stage_recipe.h"
#include "ergo/situation/value.h"

#include <memory>
#include <string>
#include <vector>

namespace ergo::situation {

/// Mounting and unmounting scene documents.
struct ISceneStage {
    virtual ~ISceneStage() = default;
    virtual bool mount_scene(std::unique_ptr<ergo::scene::Scene> scene, std::string& err) = 0;
    virtual bool unmount_scene(const std::string& scene_id, std::string& err)             = 0;
};

/// Activation of cast scenes and their actors.
struct ICastStage {
    virtual ~ICastStage() = default;
    /// The names of the cast scenes this door knows, for StageDirector::capture().
    virtual std::vector<std::string> cast_scenes() const                                             = 0;
    virtual bool read_cast(const std::string& scene, CastState& out) const                           = 0;
    virtual bool set_cast_scene(const std::string& scene, bool active, std::string& err)             = 0;
    virtual bool set_cast_actor(const std::string& scene, const std::string& actor, bool active,
                                std::string& err)                                                    = 0;
};

/// Host variables.
struct IBlackboardStage {
    virtual ~IBlackboardStage() = default;
    virtual bool read_value(const std::string& key, Value& out) const                    = 0;
    virtual bool write_value(const std::string& key, const Value& value, std::string& err) = 0;
};

/// The camera of a scene.
struct ICameraStage {
    virtual ~ICameraStage() = default;
    virtual bool read_camera(const std::string& scene, CameraSpec& out) const                    = 0;
    virtual bool write_camera(const std::string& scene, const CameraSpec& camera, std::string& err) = 0;
};

/// A place only the host knows how to reach (a chapter, a page of a script).
struct IGotoStage {
    virtual ~IGotoStage() = default;
    virtual bool go_to(const std::string& locator_json, std::string& err) = 0;
};

/// Turning loaded bytes into the host's own objects, and dropping them.
struct IAssetStage {
    virtual ~IAssetStage() = default;
    virtual void on_asset_ready(const std::string& asset, const ergo::resource::LoadedResource& res) = 0;
    virtual void on_asset_released(const std::string& asset)                                         = 0;
};

/// Non-owning. Every door may be null.
struct StageHosts {
    ISceneStage*      scenes     = nullptr;
    ICastStage*       cast       = nullptr;
    IBlackboardStage* blackboard = nullptr;
    ICameraStage*     camera     = nullptr;
    IGotoStage*       go_to      = nullptr;
    IAssetStage*      assets     = nullptr;
};

} // namespace ergo::situation
