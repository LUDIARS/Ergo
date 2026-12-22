#pragma once
// A ReviewUi on fakes, driven like a host would (tests only).

#include <memory>
#include <string>

#include "ergo/live_review/review_ui.h"
#include "fakes.h"

namespace lrtest {

/// Boundaries that contain the point, innermost first (the list is ordered inner → outer).
class PointBoundaries final : public IBoundaryProvider {
public:
    std::vector<Boundary> all;
    std::vector<Boundary> hit(PointPx p) const override {
        std::vector<Boundary> out;
        for (const auto& b : all) {
            if (p.x >= b.rect.x && p.y >= b.rect.y && p.x < b.rect.x + b.rect.w && p.y < b.rect.y + b.rect.h) {
                out.push_back(b);
            }
        }
        return out;
    }
};

inline Boundary boundary(const std::string& id, RectPx rect) {
    Boundary b;
    b.kind  = "ui";
    b.id    = id;
    b.path  = id;
    b.label = id;
    b.rect  = rect;
    return b;
}

struct UiRig {
    FakePause                     pause;
    FakeGate                      gate;
    FakeTransport                 transport;
    FakeEncoder                   encoder;
    FakeLayout                    layout;
    PointBoundaries               bounds;
    std::shared_ptr<InlineRunner> runner = std::make_shared<InlineRunner>();
    std::unique_ptr<ReviewUi>     ui;

    explicit UiRig(const std::string& name, bool with_gate = true, bool with_layout = true, bool enabled = true) {
        Config c;
        c.enabled       = enabled;
        c.praeforma_url = "https://pf.example.com";
        c.project_id    = "proj";
        c.storage_dir   = fresh_dir(name);
        c.app_name      = "Test";
        SessionDeps d;
        d.pause       = &pause;
        d.input_gate  = with_gate ? &gate : nullptr;
        d.transport   = &transport;
        d.encoder     = &encoder;
        d.layout      = with_layout ? &layout : nullptr;
        d.runner      = runner;
        d.new_uuid    = counting_uuid();
        d.now_iso8601 = [] { return std::string("2026-12-22T00:00:00.000Z"); };
        ui = std::make_unique<ReviewUi>(c, d);
        ui->session().add_boundary_provider(&bounds);
        ui->set_viewport(Viewport{800, 600, 1.0f});
    }

    bool pointer(PointerPhase phase, float x, float y, std::uint32_t mods = 0, float wheel = 0.0f) {
        PointerEvent e;
        e.phase     = phase;
        e.button    = phase == PointerPhase::Move || phase == PointerPhase::Wheel ? PointerButton::None
                                                                                  : PointerButton::Primary;
        e.x         = x;
        e.y         = y;
        e.modifiers = mods;
        e.wheel_y   = wheel;
        return ui->on_pointer(e);
    }
    void click_at(float x, float y, std::uint32_t mods = 0) {
        pointer(PointerPhase::Down, x, y, mods);
        pointer(PointerPhase::Up, x, y, mods);
    }
    void drag(PointPx from, PointPx to, std::uint32_t mods = 0, int steps = 4) {
        pointer(PointerPhase::Down, from.x, from.y, mods);
        for (int i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            pointer(PointerPhase::Move, from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t, mods);
        }
        pointer(PointerPhase::Up, to.x, to.y, mods);
    }
    /// Clicks the centre of a declared element. False when it is not declared.
    bool click(const std::string& id) {
        const auto r = ui->element_rect(id);
        if (!r) return false;
        click_at(r->x + r->w * 0.5f, r->y + r->h * 0.5f);
        return true;
    }
    bool has(const std::string& id) const { return ui->element_rect(id).has_value(); }
    bool key(Key k, std::uint32_t mods = 0) { return ui->on_key(KeyEvent{k, true, mods}); }
};

} // namespace lrtest
