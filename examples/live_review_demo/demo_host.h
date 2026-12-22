#pragma once
// live_review_demo: the parts a host wires together, shared by --check and the window: ergo_input with its gate,
// the HUD (ergo_ui_kit) with the live review's boundary and layout providers, and the ReviewUi.

#include <memory>

#include "demo_scene.h"
#include "demo_settings.h"
#include "ergo/input/input_system.h"
#include "ergo/live_review/input_gate.h"
#include "ergo/live_review/review_ui.h"
#include "ergo/live_review/ui_kit_provider.h"
#include "ergo/ui_kit/ui_kit.h"

namespace lr_demo {

struct DemoHost {
    ergo::input::InputSystem                         input;
    std::unique_ptr<ergo::live_review::InputSystemGate>  gate;
    ergo::ui_kit::UIContext                          hud;
    std::unique_ptr<ergo::live_review::UiKitBoundaries>   boundaries;
    std::unique_ptr<ergo::live_review::UiKitLayoutEditor> layout;
    std::unique_ptr<ergo::live_review::ReviewUi>     ui;
    Player                                           player;

    /// False when the HUD document cannot be read (a demo bug).
    /// `devices` = read the real keyboard / mouse / gamepad (false in --check).
    bool start(const DemoSettings& settings, ergo::live_review::SessionDeps deps, bool devices);

    /// One frame of the app: input, world time, the player and the HUD layout. Returns world dt.
    float frame(float real_dt);
};

} // namespace lr_demo
