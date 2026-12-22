// live_review_demo: HUD document and the moving player.
#include "demo_scene.h"

#include <cmath>

#include "ergo/input/input_system.h"

namespace lr_demo {

const char* hud_document_json() {
    return R"({
  "root": {
    "name": "Root", "kind": "frame", "w": 1280, "h": 720,
    "children": [
      { "name": "hud", "kind": "frame", "x": 24, "y": 24, "w": 420, "h": 72,
        "style": { "fill": [0.05, 0.05, 0.08, 0.75], "corner_radius": 8 },
        "children": [
          { "name": "hp_bar", "kind": "shape", "x": 12, "y": 12, "w": 300, "h": 20,
            "style": { "fill": [0.85, 0.2, 0.25, 1], "corner_radius": 4 } },
          { "name": "mp_bar", "kind": "shape", "x": 12, "y": 42, "w": 220, "h": 16,
            "style": { "fill": [0.25, 0.45, 0.95, 1], "corner_radius": 4 } }
        ] },
      { "name": "minimap", "kind": "frame", "x": 1056, "y": 24, "w": 200, "h": 200,
        "style": { "fill": [0.1, 0.3, 0.15, 0.85], "corner_radius": 12 } },
      { "name": "menu_button", "kind": "shape", "x": 1096, "y": 632, "w": 160, "h": 64,
        "style": { "fill": [0.95, 0.75, 0.2, 1], "corner_radius": 10 } }
    ]
  }
})";
}

void Player::update(float world_dt, const ergo::input::InputSystem* input) {
    angle_ += world_dt * 1.2f;  // stops while world time is paused
    if (!input || !input->keyboard()) return;
    const auto* kb    = input->keyboard();
    const float speed = 240.0f * world_dt;
    using ergo::input::KeyCode;
    if (kb->isKeyDown(KeyCode::Left)) offset_x_ -= speed;  // neutral while blocked (redline mode, EG-IN-1)
    if (kb->isKeyDown(KeyCode::Right)) offset_x_ += speed;
    if (kb->isKeyDown(KeyCode::Up)) offset_y_ -= speed;
    if (kb->isKeyDown(KeyCode::Down)) offset_y_ += speed;
}

ergo::ui_kit::Rect Player::rect() const {
    const float cx = kViewportWidth * 0.5f + std::cos(angle_) * 160.0f + offset_x_;
    const float cy = kViewportHeight * 0.55f + std::sin(angle_) * 120.0f + offset_y_;
    return ergo::ui_kit::Rect{cx - 24.0f, cy - 24.0f, 48.0f, 48.0f};
}

} // namespace lr_demo
