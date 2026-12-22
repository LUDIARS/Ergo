// live_review_demo: host wiring shared by --check and the window.
#include "demo_host.h"

#include <utility>

#include "ergo/world_time/world_time.h"

namespace lr_demo {

namespace lr = ergo::live_review;

bool DemoHost::start(const DemoSettings& settings, lr::SessionDeps deps, bool devices) {
    ergo::input::InputConfig ic;
    ic.enableMouse    = devices;
    ic.enableKeyboard = devices;
    ic.enableGamepad  = devices;
    input.initialize(ic);
    gate = std::make_unique<lr::InputSystemGate>(input);

    ergo::ui_kit::Document doc;
    if (!ergo::ui_kit::parse_document(hud_document_json(), doc)) return false;
    hud.set_document(std::move(doc));
    hud.set_viewport(kViewportWidth, kViewportHeight);
    hud.update(0.0f);

    lr::UiKitOptions options;
    options.pf_ids = settings.pf_ids;
    boundaries     = std::make_unique<lr::UiKitBoundaries>(hud, options);
    layout         = std::make_unique<lr::UiKitLayoutEditor>(hud, options);
    layout->set_scene(settings.scene);  // before Session::set_scene (ui_kit_provider.h)

    deps.input_gate = gate.get();
    deps.layout     = layout.get();
    ui              = std::make_unique<lr::ReviewUi>(settings.config, std::move(deps));
    ui->session().add_boundary_provider(boundaries.get());
    ui->session().set_scene(settings.scene);
    ui->set_viewport(lr::Viewport{kViewportWidth, kViewportHeight, 1.0f});
    return true;
}

float DemoHost::frame(float real_dt) {
    input.beginFrame();
    const float world_dt = ergo::world_time::Engine::instance().update(real_dt);  // 0 while paused
    player.update(world_dt, &input);
    ui->tick(real_dt);
    hud.update(real_dt);  // layout overrides (trial placement) show from this frame
    input.endFrame();
    return world_dt;
}

} // namespace lr_demo
