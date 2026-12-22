// live_review_demo --check: the window-free self check. Wires the same host as the window (world time, ergo_input
// with its gate, the HUD with the ui_kit providers, ReviewUi), then drives the redline mode and the layout tool
// by input events: the HUD part moves at once, the layout annotation carries the Pf link, input and world time
// stop in redline mode and come back after it, and discarding puts the HUD back.
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "demo_host.h"
#include "demo_modes.h"
#include "ergo/world_time/world_time.h"

namespace lr_demo {

namespace {

namespace lr = ergo::live_review;

int failed(const char* what) {
    std::printf("live_review_demo --check: FAILED: %s\n", what);
    return 1;
}

bool pointer(lr::ReviewUi& ui, lr::PointerPhase phase, float x, float y) {
    lr::PointerEvent e;
    e.phase  = phase;
    e.button = phase == lr::PointerPhase::Move ? lr::PointerButton::None : lr::PointerButton::Primary;
    e.x      = x;
    e.y      = y;
    return ui.on_pointer(e);
}

bool click(lr::ReviewUi& ui, const char* id) {
    const auto r = ui.element_rect(id);
    if (!r) return false;
    pointer(ui, lr::PointerPhase::Down, r->x + r->w * 0.5f, r->y + r->h * 0.5f);
    pointer(ui, lr::PointerPhase::Up, r->x + r->w * 0.5f, r->y + r->h * 0.5f);
    return true;
}

void drag(lr::ReviewUi& ui, float x0, float y0, float x1, float y1) {
    pointer(ui, lr::PointerPhase::Down, x0, y0);
    for (int i = 1; i <= 4; ++i) {
        const float t = static_cast<float>(i) / 4.0f;
        pointer(ui, lr::PointerPhase::Move, x0 + (x1 - x0) * t, y0 + (y1 - y0) * t);
    }
    pointer(ui, lr::PointerPhase::Up, x1, y1);
}

} // namespace

int run_check() {
    // A fixed environment: the check needs no server and no font (it does not draw).
    const std::map<std::string, std::string> env = {
        {"LIVE_REVIEW_DEMO_LAYOUT_ID", "check_scene"},
        {"LIVE_REVIEW_DEMO_PF_IDS", "hud/hp_bar=el_check_hp"},
        {"LIVE_REVIEW_DEMO_STORAGE", "live_review_demo_check"},
    };
    const DemoSettings settings = read_settings([&](const char* name) {
        const auto it = env.find(name);
        return it == env.end() ? std::string() : it->second;
    });

    DemoHost host;
    if (!host.start(settings, lr::SessionDeps{}, /*devices=*/false)) return failed("the HUD document did not load");
    auto& ui      = *host.ui;
    auto& session = ui.session();
    auto& world   = ergo::world_time::Engine::instance();
    host.frame(1.0f / 60.0f);

    const auto* bar = host.hud.find("Root/hud/hp_bar");
    if (!bar) return failed("no hud/hp_bar in the HUD");
    const ergo::ui_kit::Rect before = bar->resolved_rect;

    // Normal mode: a pointer on the game is not used, keys are not used.
    if (pointer(ui, lr::PointerPhase::Move, 640.0f, 400.0f)) return failed("a pointer on the game was taken");

    // Redline mode: the gate blocks ergo_input from the next frame, world time stops (auto pause).
    if (!click(ui, "lr.redline") || !session.in_redline()) return failed("could not enter redline mode");
    host.frame(1.0f / 60.0f);
    if (!host.input.isBlocked()) return failed("ergo_input is not blocked in redline mode (EG-LR-4)");
    if (!world.is_paused()) return failed("world time is not paused in redline mode");
    if (!pointer(ui, lr::PointerPhase::Move, 640.0f, 400.0f)) return failed("a pointer reached the game in redline mode");

    // Layout tool: pick hp_bar, drag it by (+100, +50).
    if (!ui.tool_available(lr::Tool::Layout)) return failed("no layout tool (the ui_kit layout editor is missing)");
    ui.set_tool(lr::Tool::Layout);
    const float cx = before.x + before.w * 0.5f;
    const float cy = before.y + before.h * 0.5f;
    pointer(ui, lr::PointerPhase::Down, cx, cy);
    pointer(ui, lr::PointerPhase::Up, cx, cy);
    drag(ui, cx, cy, cx + 100.0f, cy + 50.0f);
    host.frame(1.0f / 60.0f);
    const auto* moved = host.hud.find("Root/hud/hp_bar");
    if (std::fabs(moved->resolved_rect.x - (before.x + 100.0f)) > 0.5f ||
        std::fabs(moved->resolved_rect.y - (before.y + 50.0f)) > 0.5f) {
        return failed("the HUD part did not move with the layout tool (§17.2)");
    }
    const auto& list = session.annotations();
    if (list.size() != 1 || list[0].kind != lr::AnnotationKind::Layout || !list[0].target) {
        return failed("no layout annotation");
    }
    if (list[0].target->id != "hud/hp_bar") return failed("the layout annotation names another part");
    if (list[0].target->attrs_json.find("el_check_hp") == std::string::npos) {
        return failed("the layout annotation does not carry the Pf element id (attrs.pfId)");
    }
    if (!list[0].host || std::fabs(list[0].host->to.x - list[0].host->from.x - 100.0) > 0.5) {
        return failed("the layout annotation has no host rectangle before / after");
    }

    // Leaving redline mode: input and world time come back; the trial placement stays (§17.2).
    if (!click(ui, "lr.exit") || session.in_redline()) return failed("could not leave redline mode");
    host.frame(1.0f / 60.0f);
    if (host.input.isBlocked()) return failed("ergo_input is still blocked after redline mode");
    if (world.is_paused()) return failed("world time is still paused after redline mode");
    if (session.status().layout_overrides != 1) return failed("the trial placement did not stay");

    // Discard: every override is reverted, the HUD is back.
    session.discard();
    host.frame(1.0f / 60.0f);
    if (std::fabs(host.hud.find("Root/hud/hp_bar")->resolved_rect.x - before.x) > 0.5f) {
        return failed("discarding did not put the HUD part back");
    }

    for (const auto& note : settings.notes) std::printf("live_review_demo --check: note: %s\n", note.c_str());
    std::printf("live_review_demo --check: ok\n");
    return 0;
}

} // namespace lr_demo
