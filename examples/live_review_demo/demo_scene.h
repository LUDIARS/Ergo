#pragma once
// live_review_demo: the demo's HUD (an ergo_ui_kit document) and its moving "player" driven by world time and
// ergo_input. The HUD parts carry the ids a Praeforma scene uses for its elements (README.md).

#include "ergo/ui_kit/ui_kit.h"

namespace ergo::input {
class InputSystem;
}

namespace lr_demo {

constexpr int kViewportWidth  = 1280;  ///< the design viewport (logical px, 16:9)
constexpr int kViewportHeight = 720;

/// The HUD document: hud/hp_bar, hud/mp_bar, minimap, menu_button (target ids, README.md).
const char* hud_document_json();

/// A square that circles with world time and moves with the arrow keys read from ergo_input.
class Player {
public:
    /// `world_dt` is ergo_world_time's scaled delta (0 while paused).
    void update(float world_dt, const ergo::input::InputSystem* input);
    ergo::ui_kit::Rect rect() const;

private:
    float angle_    = 0.0f;
    float offset_x_ = 0.0f;
    float offset_y_ = 0.0f;
};

} // namespace lr_demo
