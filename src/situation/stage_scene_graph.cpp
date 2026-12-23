// SceneGraphStage - the scene and camera doors on an ergo::scene::SceneGraph.

#include "ergo/situation/stage_standard.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace ergo::situation {

namespace {

using ergo::scene::Camera;
using ergo::scene::CameraMode;
using ergo::scene::Vec3;

/// The eye and the look-at point the camera's view matrix uses (see Camera::view_matrix).
void eye_and_center(const Camera& camera, Vec3& eye, Vec3& center) {
    if (camera.mode == CameraMode::Orbit) {
        const float cp = std::cos(camera.pitch);
        center         = camera.target;
        eye.x          = camera.target.x + std::sin(camera.yaw) * cp * camera.distance;
        eye.y          = camera.target.y + std::sin(camera.pitch) * camera.distance;
        eye.z          = camera.target.z + std::cos(camera.yaw) * cp * camera.distance;
        return;
    }
    eye      = camera.position;
    center.x = camera.position.x + camera.front.x;
    center.y = camera.position.y + camera.front.y;
    center.z = camera.position.z + camera.front.z;
}

/// A float of the scene's camera as the number a recipe holds: the shortest decimal that reads
/// back to the same float. The camera keeps floats, so 1.6 from a recipe is 1.6f there; widening
/// it bit for bit would hand back 1.600000023841858, and a captured recipe would show that.
double recipe_number(float value) {
    if (!std::isfinite(value)) return static_cast<double>(value);
    char buf[32];
    for (int digits = 1; digits <= 9; ++digits) {
        std::snprintf(buf, sizeof(buf), "%.*g", digits, static_cast<double>(value));
        if (std::strtof(buf, nullptr) == value) break;
    }
    return std::strtod(buf, nullptr);
}

} // namespace

bool SceneGraphStage::mount_scene(std::unique_ptr<ergo::scene::Scene> scene, std::string& err) {
    if (!graph_ || !scene) {
        err = "no scene graph";
        return false;
    }
    const std::string id = scene->id();
    if (!graph_->mount(std::move(scene))) {
        err = id.empty() ? "the scene has no id" : "a scene with id '" + id + "' is already mounted";
        return false;
    }
    return true;
}

bool SceneGraphStage::unmount_scene(const std::string& scene_id, std::string& err) {
    if (!graph_ || !graph_->unmount(scene_id)) {
        err = "scene '" + scene_id + "' is not mounted";
        return false;
    }
    return true;
}

bool SceneGraphStage::read_camera(const std::string& scene, CameraSpec& out) const {
    const ergo::scene::Scene* doc = graph_ ? graph_->find_scene(scene) : nullptr;
    if (!doc) return false;
    Vec3 eye, center;
    eye_and_center(doc->camera(), eye, center);
    out.scene     = scene;
    out.pos[0]    = recipe_number(eye.x);
    out.pos[1]    = recipe_number(eye.y);
    out.pos[2]    = recipe_number(eye.z);
    out.target[0] = recipe_number(center.x);
    out.target[1] = recipe_number(center.y);
    out.target[2] = recipe_number(center.z);
    out.fov_deg   = recipe_number(doc->camera().fov_deg);
    return true;
}

bool SceneGraphStage::write_camera(const std::string& scene, const CameraSpec& camera, std::string& err) {
    ergo::scene::Scene* doc = graph_ ? graph_->find_scene(scene) : nullptr;
    if (!doc) {
        err = "scene '" + scene + "' is not mounted";
        return false;
    }
    const double dx       = camera.target[0] - camera.pos[0];
    const double dy       = camera.target[1] - camera.pos[1];
    const double dz       = camera.target[2] - camera.pos[2];
    const double distance = std::sqrt(dx * dx + dy * dy + dz * dz);
    if (!(distance > 1.0e-6) || !std::isfinite(distance)) {
        err = "camera pos and target are the same point";
        return false;
    }
    Camera& out  = doc->camera();
    out.mode     = CameraMode::Fly;
    out.position = Vec3{static_cast<float>(camera.pos[0]), static_cast<float>(camera.pos[1]),
                        static_cast<float>(camera.pos[2])};
    out.target   = Vec3{static_cast<float>(camera.target[0]), static_cast<float>(camera.target[1]),
                        static_cast<float>(camera.target[2])};
    // The front vector is the full offset to the target so read_camera() returns the same target.
    out.front    = Vec3{static_cast<float>(dx), static_cast<float>(dy), static_cast<float>(dz)};
    // Orbit fields that describe the same view, for a host that switches the mode back.
    out.distance = static_cast<float>(distance);
    out.pitch    = static_cast<float>(std::asin(-dy / distance));
    out.yaw      = static_cast<float>(std::atan2(-dx, -dz));
    out.fov_deg  = static_cast<float>(camera.fov_deg);
    return true;
}

} // namespace ergo::situation
