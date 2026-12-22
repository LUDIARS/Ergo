// ReviewSurface with test painters (§5.1, EG-LR-8): a face is painted only when the UI changed, the stroke
// being drawn does not repaint it, and a painter that throws hides the UI with one recorded line.
#include <memory>
#include <stdexcept>

#include "ergo/live_review/surface.h"
#include "surface_painter.h"
#include "ui_rig.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

namespace ergo::live_review::detail {
// surface.cpp is compiled into this test without Tela::Pictor: the real painter is not available here.
std::unique_ptr<ISurfacePainter> make_pictor_painter(const std::string&, std::string& error) {
    error = "no Pictor in this test";
    return nullptr;
}
} // namespace ergo::live_review::detail

namespace {

class CountingPainter final : public detail::ISurfacePainter {
public:
    int* calls;
    bool throw_now = false;
    explicit CountingPainter(int* c) : calls(c) {}
    ::tela::PixelSurface paint(const ::tela::Runtime& runtime) override {
        if (throw_now) throw std::runtime_error("broken font");
        ++*calls;
        const auto& vp = runtime.viewport();
        ::tela::PixelSurface s;
        s.width  = vp.width;
        s.height = vp.height;
        s.pixels.assign(static_cast<std::size_t>(vp.width) * vp.height * 4, 0);
        return s;
    }
    std::optional<::tela::TextMeasure> measure() const override { return std::nullopt; }
};

} // namespace

TEST(LiveReviewSurface, PaintsOnlyWhenTheUiChanged) {
    UiRig rig("surface_repaint");
    int calls = 0;
    ReviewSurface surface(*rig.ui, std::make_unique<CountingPainter>(&calls));
    EXPECT_TRUE(surface.ready());
    EXPECT_TRUE(surface.update());
    ASSERT_TRUE(surface.image().has_value());
    EXPECT_EQ(surface.image()->width, 800);
    EXPECT_EQ(surface.image()->height, 600);
    EXPECT_FALSE(surface.update());  // nothing changed
    rig.pointer(PointerPhase::Move, 20, 500);
    rig.ui->tick(0.016f);
    EXPECT_FALSE(surface.update());
    EXPECT_EQ(calls, 1);
    rig.click("lr.redline");  // the toolbar changes
    EXPECT_TRUE(surface.update());
    EXPECT_EQ(calls, 2);
    EXPECT_EQ(surface.paints(), 2u);
}

TEST(LiveReviewSurface, LiveStrokeDoesNotRepaint) {
    UiRig rig("surface_stroke");
    int calls = 0;
    ReviewSurface surface(*rig.ui, std::make_unique<CountingPainter>(&calls));
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Pen);
    surface.update();
    const int before = calls;
    rig.pointer(PointerPhase::Down, 100, 300);
    surface.update();
    for (int i = 1; i <= 20; ++i) {
        rig.pointer(PointerPhase::Move, 100.0f + i * 4.0f, 300.0f + i * 2.0f);
        EXPECT_FALSE(surface.update());
    }
    EXPECT_EQ(calls, before);  // neither the press nor the moves change the face
    rig.pointer(PointerPhase::Up, 180, 340);
    EXPECT_TRUE(surface.update());  // committed: in the face now
}

TEST(LiveReviewSurface, ResizeRepaints) {
    UiRig rig("surface_resize");
    int calls = 0;
    ReviewSurface surface(*rig.ui, std::make_unique<CountingPainter>(&calls));
    surface.update();
    rig.ui->set_viewport(Viewport{640, 360, 2.0f});
    EXPECT_TRUE(surface.update());
    EXPECT_EQ(surface.image()->width, 1280);
    EXPECT_EQ(surface.image()->height, 720);
}

TEST(LiveReviewSurface, CaretBlinkRepaints) {
    UiRig rig("surface_blink");
    rig.bounds.all = {boundary("a", RectPx{100, 100, 50, 20})};
    int calls = 0;
    ReviewSurface surface(*rig.ui, std::make_unique<CountingPainter>(&calls));
    rig.click("lr.redline");
    rig.click_at(110, 105);
    ASSERT_TRUE(rig.ui->note_open());
    surface.update();
    EXPECT_FALSE(surface.update());
    rig.ui->tick(0.6f);
    EXPECT_TRUE(surface.update());
}

TEST(LiveReviewSurface, ThrowingPainterHidesTheUi) {
    UiRig rig("surface_throw");
    int calls = 0;
    auto painter = std::make_unique<CountingPainter>(&calls);
    CountingPainter* raw = painter.get();
    ReviewSurface surface(*rig.ui, std::move(painter));
    surface.update();
    raw->throw_now = true;
    rig.click("lr.redline");
    EXPECT_FALSE(surface.update());
    EXPECT_FALSE(surface.ready());
    EXPECT_FALSE(surface.image().has_value());
    EXPECT_FALSE(surface.error().empty());
    EXPECT_FALSE(rig.ui->shown());
    EXPECT_FALSE(rig.pointer(PointerPhase::Down, 20, 500));  // a hidden UI takes no input
}

TEST(LiveReviewSurface, NoFontMeansNoUi) {
    UiRig rig("surface_nofont");
    ReviewSurface surface(*rig.ui);  // the stub painter factory fails like an unreadable font
    EXPECT_FALSE(surface.ready());
    EXPECT_FALSE(surface.update());
    EXPECT_FALSE(surface.image().has_value());
    EXPECT_FALSE(rig.ui->shown());
    EXPECT_FALSE(rig.ui->hidden_reason().empty());
    EXPECT_FALSE(rig.pointer(PointerPhase::Move, 700, 20));
}
