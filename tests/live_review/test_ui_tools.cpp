// Redline tools (§6.2, §17.2): tool transitions, clever selection (innermost → parent, free rectangle), the pen
// group and its note, the eraser, the layout tool's handles and arrow keys (EG-LR-10, EG-LR-12).
#include "clever_select.h"
#include "ergo/live_review/review_ui.h"
#include "ergo/live_review/stroke.h"
#include "layout_handles.h"
#include "ui_rig.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

namespace {

const Viewport kVp{800, 600, 1.0f};

void nest(UiRig& rig) {
    rig.bounds.all = {boundary("hud/hp/fill", RectPx{100, 100, 50, 20}),
                      boundary("hud/hp", RectPx{90, 90, 120, 50}),
                      boundary("hud", RectPx{50, 50, 400, 200})};
}

} // namespace

// ---- tool transitions -------------------------------------------------------------------------------

TEST(LiveReviewUiTools, ToolButtonsSwitchTools) {
    UiRig rig("tools_switch");
    rig.click("lr.redline");
    EXPECT_EQ(rig.ui->tool(), Tool::Select);
    ASSERT_TRUE(rig.click("lr.tool.pen"));
    EXPECT_EQ(rig.ui->tool(), Tool::Pen);
    ASSERT_TRUE(rig.click("lr.tool.eraser"));
    EXPECT_EQ(rig.ui->tool(), Tool::Eraser);
    ASSERT_TRUE(rig.click("lr.tool.layout"));
    EXPECT_EQ(rig.ui->tool(), Tool::Layout);
    ASSERT_TRUE(rig.click("lr.tool.select"));
    EXPECT_EQ(rig.ui->tool(), Tool::Select);
}

TEST(LiveReviewUiTools, LayoutToolNeedsALayoutEditor) {
    UiRig rig("tools_nolayout", true, false);
    rig.click("lr.redline");
    EXPECT_FALSE(rig.has("lr.tool.layout"));
    EXPECT_FALSE(rig.ui->tool_available(Tool::Layout));
    rig.ui->set_tool(Tool::Layout);
    EXPECT_EQ(rig.ui->tool(), Tool::Select);
}

TEST(LiveReviewUiTools, LeavingRedlineKeepsWhatWasMade) {
    UiRig rig("tools_exit");
    nest(rig);
    rig.click("lr.redline");
    rig.click_at(110, 105);
    ASSERT_TRUE(rig.ui->note_open());
    rig.click("lr.exit");  // the waiting selection becomes an annotation (EG-LR-6)
    EXPECT_FALSE(rig.ui->note_open());
    EXPECT_EQ(rig.ui->session().annotations().size(), 1u);
    rig.click("lr.redline");
    rig.click("lr.discard");
    ASSERT_TRUE(rig.click("lr.discard.yes"));
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
}

// ---- clever selection --------------------------------------------------------------------------------

TEST(LiveReviewUiTools, ClickSelectsInnermostAndReclickWidens) {
    UiRig rig("select_widen");
    nest(rig);
    rig.click("lr.redline");
    rig.click_at(110, 105);
    ASSERT_TRUE(rig.ui->note_open());
    rig.click_at(111, 106);  // the same place: the parent
    rig.ui->on_text("HP をもう少し左へ");
    rig.key(Key::Enter);
    const auto& list = rig.ui->session().annotations();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].kind, AnnotationKind::Select);
    ASSERT_TRUE(list[0].target.has_value());
    EXPECT_EQ(list[0].target->id, "hud/hp");
    EXPECT_EQ(list[0].note, "HP をもう少し左へ");
    EXPECT_TRUE(*list[0].rect == normalize_rect(RectPx{90, 90, 120, 50}, kVp));
}

TEST(LiveReviewUiTools, WheelWidensAndNarrows) {
    UiRig rig("select_wheel");
    nest(rig);
    rig.click("lr.redline");
    rig.click_at(110, 105);
    rig.pointer(PointerPhase::Wheel, 110, 105, 0, 1.0f);
    rig.pointer(PointerPhase::Wheel, 110, 105, 0, 1.0f);
    rig.pointer(PointerPhase::Wheel, 110, 105, 0, 1.0f);  // stays at the outermost
    rig.pointer(PointerPhase::Wheel, 110, 105, 0, -1.0f);
    rig.key(Key::Enter);
    ASSERT_EQ(rig.ui->session().annotations().size(), 1u);
    EXPECT_EQ(rig.ui->session().annotations()[0].target->id, "hud/hp");
}

TEST(LiveReviewUiTools, DragMakesAFreeRectangle) {
    UiRig rig("select_free");
    nest(rig);
    rig.click("lr.redline");
    rig.drag(PointPx{500, 300}, PointPx{560, 340});  // no boundary here
    ASSERT_TRUE(rig.ui->note_open());
    rig.key(Key::Enter);  // an empty note is fine
    // Shift on a boundary also draws a free rectangle.
    rig.drag(PointPx{105, 102}, PointPx{140, 115}, kModShift);
    rig.key(Key::Enter);
    const auto& list = rig.ui->session().annotations();
    ASSERT_EQ(list.size(), 2u);
    EXPECT_FALSE(list[0].target.has_value());
    EXPECT_TRUE(*list[0].rect == normalize_rect(RectPx{500, 300, 60, 40}, kVp));
    EXPECT_FALSE(list[1].target.has_value());
}

TEST(LiveReviewUiTools, ClickWithoutBoundarySaysWhy) {
    UiRig rig("select_none");
    rig.click("lr.redline");
    rig.click_at(500, 500);
    EXPECT_FALSE(rig.ui->note_open());
    EXPECT_FALSE(rig.ui->message().empty());
    EXPECT_TRUE(rig.has("lr.message"));
}

TEST(LiveReviewUiTools, EscapeCancelsTheWaitingSelection) {
    UiRig rig("select_escape");
    nest(rig);
    rig.click("lr.redline");
    rig.click_at(110, 105);
    rig.key(Key::Escape);
    EXPECT_FALSE(rig.ui->note_open());
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
}

TEST(LiveReviewUiTools, CleverSelectCandidate) {
    using ui::SelectCandidate;
    SelectCandidate c = SelectCandidate::boundaries({boundary("a", RectPx{0, 0, 1, 1}), boundary("b", RectPx{0, 0, 2, 2})}, 0,
                                                    PointPx{0, 0});
    EXPECT_EQ(c.target()->id, "a");
    EXPECT_TRUE(c.widen());
    EXPECT_EQ(c.target()->id, "b");
    EXPECT_FALSE(c.widen());
    EXPECT_TRUE(c.narrow());
    EXPECT_FALSE(c.narrow());
    SelectCandidate f = SelectCandidate::free_rect(RectPx{1, 2, 3, 4});
    EXPECT_FALSE(f.has_target());
    EXPECT_EQ(f.target(), nullptr);
    EXPECT_FALSE(f.widen());
    EXPECT_EQ(ui::keep_index({boundary("a", {}), boundary("b", {})}, 1, {boundary("a", {}), boundary("b", {})}), 1u);
    EXPECT_EQ(ui::keep_index({boundary("a", {})}, 0, {boundary("c", {})}), 0u);
    const RectPx r = ui::rect_between(PointPx{10, 20}, PointPx{4, 2});
    EXPECT_FLOAT_EQ(r.x, 4.0f);
    EXPECT_FLOAT_EQ(r.h, 18.0f);
}

// ---- pen and eraser ---------------------------------------------------------------------------------------

TEST(LiveReviewUiTools, PenStrokesFormOneAnnotation) {
    UiRig rig("pen_group");
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Pen);
    rig.drag(PointPx{100, 300}, PointPx{200, 360});
    ASSERT_TRUE(rig.ui->note_open());
    rig.drag(PointPx{100, 360}, PointPx{200, 300});  // the second stroke of an ×
    rig.ui->on_text("ここを詰める");
    rig.key(Key::Enter);
    const auto& list = rig.ui->session().annotations();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].kind, AnnotationKind::Pen);
    EXPECT_EQ(list[0].strokes.size(), 2u);
    EXPECT_EQ(list[0].note, "ここを詰める");
}

TEST(LiveReviewUiTools, LiveStrokeIsForTheHostOnly) {
    UiRig rig("pen_live");
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Pen);
    rig.pointer(PointerPhase::Down, 100, 300);
    const std::uint64_t before = rig.ui->revision();
    for (int i = 1; i <= 10; ++i) rig.pointer(PointerPhase::Move, 100.0f + i * 5.0f, 300.0f + i * 3.0f);
    EXPECT_EQ(rig.ui->revision(), before);  // EG-LR-8: the UI face does not change while drawing
    EXPECT_EQ(rig.ui->live_stroke().points.size(), 11u);
    rig.pointer(PointerPhase::Up, 160, 333);
    EXPECT_TRUE(rig.ui->live_stroke().points.empty());
    EXPECT_TRUE(rig.ui->revision() > before);  // the committed stroke is in the face
}

TEST(LiveReviewUiTools, EraserRemovesStrokesAndSelections) {
    UiRig rig("eraser");
    nest(rig);
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Pen);
    rig.drag(PointPx{300, 400}, PointPx{400, 400});
    rig.key(Key::Enter);
    rig.ui->set_tool(Tool::Select);
    rig.click_at(110, 105);
    rig.key(Key::Enter);
    ASSERT_EQ(rig.ui->session().annotations().size(), 2u);
    rig.ui->set_tool(Tool::Eraser);
    rig.drag(PointPx{350, 380}, PointPx{350, 420});  // crosses the stroke
    ASSERT_EQ(rig.ui->session().annotations().size(), 1u);
    EXPECT_EQ(rig.ui->session().annotations()[0].kind, AnnotationKind::Select);
    rig.click_at(101, 110);  // on the selection frame
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
}

TEST(LiveReviewUiTools, SwitchingToolsCommitsThePenGroup) {
    UiRig rig("eraser_pen_note");
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Pen);
    rig.drag(PointPx{300, 400}, PointPx{400, 400});
    ASSERT_TRUE(rig.ui->note_open());
    rig.ui->set_tool(Tool::Eraser);  // switching tools commits the group
    EXPECT_EQ(rig.ui->session().annotations().size(), 1u);
    EXPECT_FALSE(rig.ui->note_open());
}

// ---- layout ------------------------------------------------------------------------------------------

TEST(LiveReviewUiTools, LayoutHandlesGeometry) {
    const RectPx r{100, 100, 80, 40};
    const auto h = ui::handle_rects(r);
    EXPECT_FLOAT_EQ(h[0].x + h[0].w * 0.5f, 140.0f);  // N at the top centre
    EXPECT_EQ(ui::hit_handle(r, PointPx{180, 140}), ui::Handle::SE);
    EXPECT_EQ(ui::hit_handle(r, PointPx{100, 100}), ui::Handle::NW);
    EXPECT_EQ(ui::hit_handle(r, PointPx{140, 120}), ui::Handle::Body);
    EXPECT_EQ(ui::hit_handle(r, PointPx{300, 300}), ui::Handle::None);
    const RectPx moved = ui::drag_rect(r, ui::Handle::Body, 10, -5);
    EXPECT_FLOAT_EQ(moved.x, 110.0f);
    EXPECT_FLOAT_EQ(moved.y, 95.0f);
    const RectPx grown = ui::drag_rect(r, ui::Handle::SE, 20, 10);
    EXPECT_FLOAT_EQ(grown.w, 100.0f);
    EXPECT_FLOAT_EQ(grown.h, 50.0f);
    const RectPx squashed = ui::drag_rect(r, ui::Handle::W, 500, 0);  // keeps the minimum, right edge stays
    EXPECT_FLOAT_EQ(squashed.w, ui::kMinLayoutSize);
    EXPECT_FLOAT_EQ(squashed.x + squashed.w, 180.0f);
    EXPECT_FLOAT_EQ(ui::nudge(r, Key::Left, 0).x, 99.0f);
    EXPECT_FLOAT_EQ(ui::nudge(r, Key::Down, kModShift).y, 110.0f);
    EXPECT_FLOAT_EQ(ui::nudge(r, Key::Enter, 0).x, 100.0f);
}

TEST(LiveReviewUiTools, LayoutDragMovesAndCommits) {
    UiRig rig("layout_drag");
    nest(rig);
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Layout);
    rig.click_at(110, 105);  // picks the innermost editable part
    ASSERT_TRUE(rig.has("lr.marks.0"));
    rig.drag(PointPx{125, 110}, PointPx{145, 120});  // body: +20, +10
    EXPECT_TRUE(rig.layout.apply_calls > 1);          // applied while moving (§17.2)
    const auto& list = rig.ui->session().annotations();
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].kind, AnnotationKind::Layout);
    EXPECT_EQ(list[0].target->id, "hud/hp/fill");
    EXPECT_TRUE(*list[0].to_rect == normalize_rect(RectPx{120, 110, 50, 20}, kVp));
    // The SE handle resizes the same annotation (EG-LR-12).
    rig.drag(PointPx{170, 130}, PointPx{190, 140});
    ASSERT_EQ(rig.ui->session().annotations().size(), 1u);
    EXPECT_TRUE(*rig.ui->session().annotations()[0].to_rect == normalize_rect(RectPx{120, 110, 70, 30}, kVp));
    EXPECT_TRUE(rig.has("lr.trial"));
}

TEST(LiveReviewUiTools, ArrowKeysNudgeTheTarget) {
    UiRig rig("layout_keys");
    nest(rig);
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Layout);
    rig.click_at(110, 105);
    rig.key(Key::Right);
    rig.key(Key::Down, kModShift);
    ASSERT_EQ(rig.ui->session().annotations().size(), 1u);
    EXPECT_TRUE(*rig.ui->session().annotations()[0].to_rect == normalize_rect(RectPx{101, 110, 50, 20}, kVp));
    rig.key(Key::Left);
    rig.key(Key::Up, kModShift);  // back at the original place: the annotation goes (EG-LR-12)
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
}

TEST(LiveReviewUiTools, RefusedLayoutMakesNoAnnotation) {
    UiRig rig("layout_refused");
    nest(rig);
    rig.layout.refuse = true;
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Layout);
    rig.click_at(110, 105);
    rig.drag(PointPx{125, 110}, PointPx{145, 120});
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);  // EG-LR-10
    rig.key(Key::Right);
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
    EXPECT_FALSE(rig.ui->message().empty());
}

TEST(LiveReviewUiTools, NotEditablePartSaysWhy) {
    UiRig rig("layout_locked");
    nest(rig);
    rig.layout.not_editable = {"hud/hp/fill", "hud/hp", "hud"};
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Layout);
    rig.click_at(110, 105);
    EXPECT_FALSE(rig.ui->message().empty());
    rig.key(Key::Right);
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
}

TEST(LiveReviewUiTools, RevertAllFromTheToolbar) {
    UiRig rig("layout_revert_all");
    nest(rig);
    rig.click("lr.redline");
    rig.ui->set_tool(Tool::Layout);
    rig.click_at(110, 105);
    rig.key(Key::Right);
    ASSERT_TRUE(rig.click("lr.revert_all"));
    EXPECT_EQ(rig.ui->session().annotations().size(), 0u);
    EXPECT_EQ(rig.ui->session().layout_override_count(), 0u);
    EXPECT_FALSE(rig.has("lr.trial"));
}
