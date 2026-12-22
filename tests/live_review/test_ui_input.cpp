// ReviewUi's input contract (§5.2, EG-LR-4): in redline mode every event is taken; otherwise only a pointer on
// the toolbar. The toolbar's controls (pause, redline, exit) and the missing-IInputGate line (§5.5).
#include "ergo/live_review/review_ui.h"
#include "ui_rig.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

TEST(LiveReviewUiInput, NormalModeTakesOnlyToolbarPointer) {
    UiRig rig("ui_normal");
    ASSERT_TRUE(rig.has("lr.toolbar"));
    const RectPx bar = *rig.ui->element_rect("lr.toolbar");
    // On a button and on the toolbar's own background: taken.
    const RectPx pause = *rig.ui->element_rect("lr.pause");
    EXPECT_TRUE(rig.pointer(PointerPhase::Move, pause.x + 2, pause.y + 2));
    EXPECT_TRUE(rig.pointer(PointerPhase::Move, bar.x + 2, bar.y + 2));
    // Elsewhere: the app's.
    EXPECT_FALSE(rig.pointer(PointerPhase::Move, 20, 500));
    EXPECT_FALSE(rig.pointer(PointerPhase::Down, 20, 500));
    EXPECT_FALSE(rig.pointer(PointerPhase::Up, 20, 500));
    EXPECT_FALSE(rig.pointer(PointerPhase::Wheel, 20, 500, 0, 1.0f));
    EXPECT_FALSE(rig.key(Key::Enter));
    EXPECT_FALSE(rig.key(Key::Left));
    EXPECT_FALSE(rig.ui->on_text("a"));
}

TEST(LiveReviewUiInput, RedlineTakesEverything) {
    UiRig rig("ui_redline");
    ASSERT_TRUE(rig.click("lr.redline"));
    ASSERT_TRUE(rig.ui->session().in_redline());
    EXPECT_TRUE(rig.gate.blocked);
    EXPECT_TRUE(rig.pointer(PointerPhase::Move, 20, 500));
    EXPECT_TRUE(rig.pointer(PointerPhase::Down, 20, 500, 0));
    EXPECT_TRUE(rig.pointer(PointerPhase::Up, 20, 500, 0));
    EXPECT_TRUE(rig.pointer(PointerPhase::Wheel, 20, 500, 0, -1.0f));
    PointerEvent secondary;
    secondary.phase  = PointerPhase::Down;
    secondary.button = PointerButton::Secondary;
    secondary.x      = 30;
    secondary.y      = 30;
    EXPECT_TRUE(rig.ui->on_pointer(secondary));
    EXPECT_TRUE(rig.key(Key::Enter));
    EXPECT_TRUE(rig.key(Key::Tab));
    EXPECT_TRUE(rig.ui->on_key(KeyEvent{Key::Left, false, 0}));  // releases too
    EXPECT_TRUE(rig.ui->on_text("あ"));
    // Leaving redline: the app gets its input back and the gate is open again.
    ASSERT_TRUE(rig.click("lr.exit"));
    EXPECT_FALSE(rig.ui->session().in_redline());
    EXPECT_FALSE(rig.gate.blocked);
    EXPECT_FALSE(rig.pointer(PointerPhase::Down, 20, 500));
    EXPECT_FALSE(rig.key(Key::Enter));
}

TEST(LiveReviewUiInput, PauseButtonTogglesTheUserPause) {
    UiRig rig("ui_pause");
    ASSERT_TRUE(rig.click("lr.pause"));
    EXPECT_TRUE(rig.ui->session().status().paused_by_user);
    EXPECT_TRUE(rig.pause.is_paused());
    ASSERT_TRUE(rig.click("lr.pause"));
    EXPECT_FALSE(rig.pause.is_paused());
}

TEST(LiveReviewUiInput, MissingInputGateIsShown) {
    UiRig without("ui_nogate", false);
    EXPECT_TRUE(without.has("lr.no_gate"));
    without.click("lr.redline");
    EXPECT_TRUE(without.has("lr.no_gate"));  // in redline mode as well
    UiRig with("ui_gate", true);
    EXPECT_FALSE(with.has("lr.no_gate"));
}

TEST(LiveReviewUiInput, DisabledOrHiddenTakesNothing) {
    UiRig off("ui_disabled", true, true, false);
    EXPECT_FALSE(off.has("lr.toolbar"));
    EXPECT_FALSE(off.pointer(PointerPhase::Down, 700, 20));
    EXPECT_FALSE(off.key(Key::Enter));

    UiRig rig("ui_hidden");
    rig.click("lr.redline");
    rig.ui->hide("test");
    EXPECT_FALSE(rig.ui->shown());
    EXPECT_FALSE(rig.has("lr.toolbar"));
    EXPECT_FALSE(rig.pointer(PointerPhase::Down, 20, 500));
    EXPECT_FALSE(rig.key(Key::Enter));
    EXPECT_FALSE(rig.ui->on_text("x"));
}

TEST(LiveReviewUiInput, SubmitExistsOnlyWithAnnotations) {
    UiRig rig("ui_submit");
    rig.bounds.all = {boundary("hud/hp", RectPx{100, 100, 50, 20})};
    rig.click("lr.redline");
    EXPECT_FALSE(rig.has("lr.submit"));  // EG-LR-2
    rig.click_at(110, 105);
    rig.key(Key::Enter);
    ASSERT_EQ(rig.ui->session().annotations().size(), 1u);
    ASSERT_TRUE(rig.click("lr.submit"));
    rig.ui->tick(0.016f);  // sending starts on the tick (EG-LR-5)
    EXPECT_EQ(rig.transport.requests.size(), 1u);
    EXPECT_FALSE(rig.ui->session().in_redline());
}

TEST(LiveReviewUiInput, DockMovesTheToolbar) {
    UiRig rig("ui_dock");
    const RectPx right = *rig.ui->element_rect("lr.toolbar");
    EXPECT_TRUE(right.x + right.w > 700.0f);
    rig.ui->set_dock(Dock::BottomLeft);
    const RectPx bl = *rig.ui->element_rect("lr.toolbar");
    EXPECT_TRUE(bl.x < 20.0f);
    EXPECT_NEAR(bl.y + bl.h, 592.0f, 1.0f);
    rig.ui->set_collapsed(true);
    EXPECT_FALSE(rig.has("lr.state"));
    EXPECT_TRUE(rig.has("lr.redline"));
}
