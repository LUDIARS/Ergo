#include "preview_window.h"

#include "pose_camera.h"
#include "preview_gpu.h"
#include "preview_mesh.h"
#include "preview_surface.h"
#include "ergo/studio/platform/sha256.h"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <deque>
#include <mutex>
#include <stdexcept>

namespace ergo::studio::plugins::asset_import {
namespace fs = std::filesystem;
namespace {

struct Window {
    PreviewSurface surface;
    pictor::VulkanContext vk;
    std::unique_ptr<PreviewRenderer> renderer;

    Window(const fs::path& shaders) {
        pictor::VulkanContextConfig config;
        config.app_name = "Ergo Studio Visus";
        config.enable_swapchain_transfer_src = true;
        config.create_default_render_pass = false;
        config.frames_in_flight = 1;
        if (!vk.initialize(&surface, config)) throw std::runtime_error(vk.init_result().detail);
        renderer = std::make_unique<PreviewRenderer>(vk, shaders);
    }
};

float wrap_degrees(float deg) {
    while (deg > 180.0f) deg -= 360.0f;
    while (deg < -180.0f) deg += 360.0f;
    return deg;
}

} // namespace

struct PreviewWindow::State {
    State(fs::path shader_dir, host::LogFn logger) : shaders(std::move(shader_dir)), log(std::move(logger)) {}
    fs::path shaders;
    host::LogFn log;
    std::mutex mutex;
    std::deque<CaptureRequest> pending;
    std::unique_ptr<Window> window;
    fs::path project;

    // Pose camera (pose_camera.h). The window is interactive once a model is
    // shown: drag to orbit, wheel to dolly, 1-6 for presets, [ ] for the
    // deformation amount, P/B to toggle pose/breathing, R to reset, W to
    // cycle the display mode (cel / wireframe / cel+wireframe / formula
    // wireframe), 7/8/9/0 to pick one directly, F to toggle the procedural
    // SDF face (face_feature.h), T to toggle its tessellation displacement.
    PoseCameraState camera;
    PreviewScene mesh;
    float mesh_radius = 0.6f;
    std::uint64_t mesh_revision = 0;
    std::string model_name;
    bool dirty = true;
    bool dragging = false;
    double last_cursor_x = 0, last_cursor_y = 0;
    // Preset tween: interpolate the camera fields, weights follow smoothly.
    bool tweening = false;
    float tween_t = 0;
    PoseCameraState tween_from, tween_to;
    std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point last_pump = started;
    std::string title;

    float elapsed() const {
        return std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count();
    }

    void start_tween(const PosePreset& preset) {
        tween_from = camera;
        tween_to = camera;
        apply_pose_preset(tween_to, preset);
        tween_t = 0;
        tweening = true;
    }

    void apply_request_pose(const CaptureRequest& request) {
        if (const auto* preset = find_pose_preset(request.pose_preset.c_str()))
            apply_pose_preset(camera, *preset);
        if (request.azimuth_deg) camera.azimuth_deg = *request.azimuth_deg;
        if (request.elevation_deg) camera.elevation_deg = *request.elevation_deg;
        if (request.fov_deg) camera.fov_deg = *request.fov_deg;
        if (request.pose_amount) {
            camera.amount = std::clamp(*request.pose_amount, 0.0f, 2.0f);
            camera.enabled = camera.amount > 0;
        }
        if (request.display_mode) camera.display_mode = *request.display_mode;
        if (request.face_mode) camera.face_mode = *request.face_mode;
        if (request.face_preset) camera.face_preset = *request.face_preset;
        if (request.glasses_correction) camera.glasses_correction = *request.glasses_correction;
        if (request.mj_lighting) camera.mj_lighting = *request.mj_lighting;
        if (request.mj_light_mask) camera.mj_light_mask = *request.mj_light_mask;
        camera.weights = pose_weights_for(camera.azimuth_deg, camera.elevation_deg);
        tweening = false;
        dirty = true;
    }

    void install_input() {
        GLFWwindow* glfw = window->surface.window();
        glfwSetWindowUserPointer(glfw, this);
        glfwSetMouseButtonCallback(glfw, [](GLFWwindow* w, int button, int action, int) {
            auto* self = static_cast<State*>(glfwGetWindowUserPointer(w));
            if (button == GLFW_MOUSE_BUTTON_LEFT) {
                self->dragging = action == GLFW_PRESS;
                glfwGetCursorPos(w, &self->last_cursor_x, &self->last_cursor_y);
            }
        });
        glfwSetCursorPosCallback(glfw, [](GLFWwindow* w, double x, double y) {
            auto* self = static_cast<State*>(glfwGetWindowUserPointer(w));
            if (!self->dragging) return;
            self->camera.azimuth_deg = wrap_degrees(
                self->camera.azimuth_deg + static_cast<float>(x - self->last_cursor_x) * 0.4f);
            self->camera.elevation_deg = std::clamp(
                self->camera.elevation_deg + static_cast<float>(y - self->last_cursor_y) * 0.4f,
                -60.0f, 70.0f);
            self->last_cursor_x = x;
            self->last_cursor_y = y;
            self->tweening = false;
            self->dirty = true;
        });
        glfwSetScrollCallback(glfw, [](GLFWwindow* w, double, double y_offset) {
            auto* self = static_cast<State*>(glfwGetWindowUserPointer(w));
            self->camera.distance_scale = std::clamp(
                self->camera.distance_scale * std::exp(static_cast<float>(-y_offset) * 0.1f),
                0.35f, 3.0f);
            self->dirty = true;
        });
        glfwSetKeyCallback(glfw, [](GLFWwindow* w, int key, int, int action, int) {
            if (action != GLFW_PRESS) return;
            auto* self = static_cast<State*>(glfwGetWindowUserPointer(w));
            const auto& presets = pose_presets();
            if (key >= GLFW_KEY_1 && key <= GLFW_KEY_6) {
                self->start_tween(presets[static_cast<std::size_t>(key - GLFW_KEY_1)]);
            } else if (key == GLFW_KEY_P) {
                self->camera.enabled = !self->camera.enabled;
            } else if (key == GLFW_KEY_B) {
                self->camera.breath = !self->camera.breath;
            } else if (key == GLFW_KEY_LEFT_BRACKET) {
                self->camera.amount = std::clamp(self->camera.amount - 0.1f, 0.0f, 2.0f);
            } else if (key == GLFW_KEY_RIGHT_BRACKET) {
                self->camera.amount = std::clamp(self->camera.amount + 0.1f, 0.0f, 2.0f);
            } else if (key == GLFW_KEY_R) {
                self->start_tween(presets[3]); // 斜め45°
            } else if (key == GLFW_KEY_W) {
                self->camera.display_mode =
                    next_preview_display_mode(self->camera.display_mode);
            } else if (key == GLFW_KEY_7) {
                self->camera.display_mode = PreviewDisplayMode::Cel;
            } else if (key == GLFW_KEY_8) {
                self->camera.display_mode = PreviewDisplayMode::Wireframe;
            } else if (key == GLFW_KEY_9) {
                self->camera.display_mode = PreviewDisplayMode::CelWireframe;
            } else if (key == GLFW_KEY_0) {
                self->camera.display_mode = PreviewDisplayMode::FormulaWireframe;
            } else if (key == GLFW_KEY_F) {
                self->camera.face_mode = self->camera.face_mode == FaceFeatureMode::Off
                    ? FaceFeatureMode::Fragment : FaceFeatureMode::Off;
            } else if (key == GLFW_KEY_G) {
                self->camera.glasses_correction = !self->camera.glasses_correction;
            } else if (key == GLFW_KEY_L) {
                self->camera.mj_lighting = !self->camera.mj_lighting;
            } else if (key == GLFW_KEY_T) {
                self->camera.face_mode =
                    self->camera.face_mode == FaceFeatureMode::Tessellated
                        ? FaceFeatureMode::Fragment
                        : FaceFeatureMode::Tessellated;
            } else {
                return;
            }
            self->dirty = true;
        });
    }

    void update_title() {
        char buffer[384];
        std::snprintf(buffer, sizeof(buffer),
                      "Ergo Studio — Visus | %s | %s | 表示 %s (W) | %s (F/T) 眼鏡%s (G) Mj照明%s (L) | 方位 %.0f° 仰角 %.0f° FOV %.0f° 変形 %.2f%s",
                      model_name.c_str(),
                      pose_name(camera.weights, camera.enabled, camera.amount),
                      preview_display_mode_name(camera.display_mode),
                      face_feature_mode_name(camera.face_mode),
                      camera.glasses_correction ? "追従" : "固定",
                      camera.mj_lighting ? "ON" : "OFF",
                      camera.azimuth_deg, camera.elevation_deg, camera.fov_deg,
                      camera.amount, camera.enabled ? "" : " (OFF)");
        if (title != buffer) {
            title = buffer;
            glfwSetWindowTitle(window->surface.window(), title.c_str());
        }
    }

    // Advance tween + weight smoothing; returns true when a redraw is due.
    bool advance(float dt) {
        bool active = dirty;
        if (tweening) {
            tween_t += dt / 1.1f;
            const float k = std::min(tween_t, 1.0f);
            const float e = k < 0.5f ? 4 * k * k * k
                                     : 1.0f - std::pow(-2.0f * k + 2.0f, 3.0f) / 2.0f;
            const auto mix = [e](float a, float b) { return a + (b - a) * e; };
            camera.azimuth_deg = wrap_degrees(
                tween_from.azimuth_deg
                + wrap_degrees(tween_to.azimuth_deg - tween_from.azimuth_deg) * e);
            camera.elevation_deg = mix(tween_from.elevation_deg, tween_to.elevation_deg);
            camera.fov_deg = mix(tween_from.fov_deg, tween_to.fov_deg);
            camera.distance_scale = mix(tween_from.distance_scale, tween_to.distance_scale);
            camera.target_y = mix(tween_from.target_y, tween_to.target_y);
            if (k >= 1.0f) tweening = false;
            active = true;
        }
        const PoseWeights target = camera.enabled
            ? pose_weights_for(camera.azimuth_deg, camera.elevation_deg)
            : PoseWeights{0, 0, 0, 0, camera.weights.twist_sign};
        smooth_pose_weights(camera.weights, target, dt);
        const float settled = std::abs(camera.weights.low - target.low)
                            + std::abs(camera.weights.high - target.high)
                            + std::abs(camera.weights.side - target.side)
                            + std::abs(camera.weights.front - target.front);
        if (settled > 0.002f) active = true;
        if (camera.enabled && camera.breath && camera.amount > 0.02f
            && glfwGetWindowAttrib(window->surface.window(), GLFW_FOCUSED))
            active = true;
        // Flame brooch flicker animates even with the pose settled.
        if (camera.mj_lighting
            && glfwGetWindowAttrib(window->surface.window(), GLFW_FOCUSED))
            active = true;
        return active;
    }
};

PreviewWindow::PreviewWindow(fs::path shaders, host::LogFn log)
    : state_(std::make_unique<State>(std::move(shaders), std::move(log))) {}

PreviewWindow::~PreviewWindow() = default;

bool PreviewWindow::request(CaptureRequest request) {
    std::lock_guard<std::mutex> lock(state_->mutex);
    const auto duplicate = std::find_if(state_->pending.begin(), state_->pending.end(), [&](const auto& queued) {
        return queued.definition == request.definition && queued.revision == request.revision &&
               queued.capture == request.capture && queued.explicit_request == request.explicit_request &&
               queued.pose_preset == request.pose_preset &&
               queued.azimuth_deg == request.azimuth_deg &&
               queued.elevation_deg == request.elevation_deg &&
               queued.fov_deg == request.fov_deg &&
               queued.pose_amount == request.pose_amount &&
               queued.display_mode == request.display_mode &&
               queued.face_mode == request.face_mode &&
               queued.face_preset == request.face_preset &&
               queued.glasses_correction == request.glasses_correction &&
               queued.mj_lighting == request.mj_lighting &&
               queued.mj_light_mask == request.mj_light_mask;
    });
    if (duplicate != state_->pending.end()) return true;
    if (state_->pending.size() >= 32) return false;
    if (request.explicit_request) state_->pending.push_front(std::move(request));
    else state_->pending.push_back(std::move(request));
    return true;
}

void PreviewWindow::pump(const fs::path& project_root) {
    auto& state = *state_;
    if (state.project != project_root || (state.window && state.window->surface.should_close())) close();
    state.project = project_root;
    if (project_root.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    const float dt = std::clamp(
        std::chrono::duration<float>(now - state.last_pump).count(), 0.0f, 0.1f);
    state.last_pump = now;
    auto catalog_root = project_root / kCatalogDirectory;
    std::optional<CaptureRequest> request;
    {
        std::lock_guard<std::mutex> lock(state.mutex);
        if (!state.pending.empty()) {
            request = std::move(state.pending.front());
            state.pending.pop_front();
        }
    }
    try {
        if (request && request->definition.parent_path().parent_path() == catalog_root) {
            const auto definition = read_bounded(request->definition, kMaxVisusBytes);
            const auto model = read_bounded(request->source, kMaxModelBytes);
            if (definition && model
                && platform::sha256_hex(platform::sha256_hex(*definition) + platform::sha256_hex(*model)) == request->revision
                && (request->explicit_request || !request->capture
                    || !has_capture(FolderAssetCatalog(catalog_root).find(request->name), request->revision))) {
                state.mesh = preview_mesh(request->source, *model);
                state.mesh_radius = state.mesh.radius;
                ++state.mesh_revision;
                state.model_name = request->name;
                if (request->pose_specified()) state.apply_request_pose(*request);
                if (!state.window) {
                    state.window = std::make_unique<Window>(state.shaders);
                    state.install_input();
                }
                if (request->capture) {
                    // Catalog thumbnails stay neutral (legacy angle, no
                    // deformation) unless the caller asked for a pose or
                    // a display mode (pose_specified covers both).
                    PoseCameraState shot = state.camera;
                    if (!request->pose_specified()) {
                        shot = PoseCameraState{};
                        shot.weights = pose_weights_for(shot.azimuth_deg, shot.elevation_deg);
                    }
                    const auto frame = make_preview_frame(
                        shot, state.mesh_radius, 1.0f, state.elapsed(),
                        !request->pose_specified(), 900.0f, state.mesh.model_height,
                        shot.face_preset.value_or(state.mesh.face_preset),
                        {state.mesh.glasses_pivot[0], state.mesh.glasses_pivot[1],
                         state.mesh.glasses_pivot[2]},
                        state.mesh.has_glasses);
                    const auto png = state.window->renderer->draw(
                        state.mesh, state.mesh_revision, frame, true);
                    FolderAssetCatalog catalog(catalog_root);
                    store_capture(catalog, *request, png);
                }
                state.dirty = true;
            }
        }
        if (state.window && !state.mesh.vertices.empty() && state.advance(dt)) {
            const auto frame = make_preview_frame(
                state.camera, state.mesh_radius, 1.0f, state.elapsed(), false,
                900.0f, state.mesh.model_height,
                state.camera.face_preset.value_or(state.mesh.face_preset),
                {state.mesh.glasses_pivot[0], state.mesh.glasses_pivot[1],
                 state.mesh.glasses_pivot[2]},
                state.mesh.has_glasses);
            state.window->renderer->draw(state.mesh, state.mesh_revision, frame, false);
            state.update_title();
            state.dirty = false;
        }
    } catch (const std::exception& error) {
        close();
        if (state.log) state.log("warn", "[asset_import] Visus preview: " + std::string(error.what()));
    }
}

void PreviewWindow::close() {
    state_->window.reset();
    state_->mesh = PreviewScene{};
    state_->title.clear();
}

} // namespace ergo::studio::plugins::asset_import
