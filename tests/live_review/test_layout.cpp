// Layout annotations (§17.2, §17.6 Ergo rows): one per part (EG-LR-12), refused apply (EG-LR-10), discard
// reverts all, the (scene, target_id) key, the layout shot, layout sending off by default (§13 ②b).
#include <string>

#include "ergo/live_review/session.h"
#include "ergo/live_review/stroke.h"
#include "fakes.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

namespace {

struct Rig {
    FakePause                     pause;
    FakeGate                      gate;
    FakeTransport                 transport;
    FakeLayout                    layout;
    FakeCapture                   capture;
    std::shared_ptr<InlineRunner> runner = std::make_shared<InlineRunner>();

    Config config(const std::string& name, bool send_layout = false) {
        Config c;
        c.enabled       = true;
        c.praeforma_url = "https://pf.example.com";
        c.project_id    = "proj";
        c.storage_dir   = fresh_dir(name);
        c.send_layout   = send_layout;
        return c;
    }
    SessionDeps deps(bool with_capture = false) {
        SessionDeps d;
        d.pause       = &pause;
        d.input_gate  = &gate;
        d.transport   = &transport;
        d.layout      = &layout;
        d.capture     = with_capture ? &capture : nullptr;
        d.runner      = runner;
        d.new_uuid    = counting_uuid();
        d.now_iso8601 = [] { return std::string("2026-12-22T00:00:00.000Z"); };
        return d;
    }
};

void open(Session& s, const char* scene = "01JHOME") {
    s.set_viewport(Viewport{1000, 1000, 1.0f});
    s.set_scene(SceneRef{scene, "", "Home"});
    s.enter_redline();
}

const Annotation* layout_of(const Session& s, const std::string& id) {
    for (const Annotation& a : s.annotations()) {
        if (a.kind == AnnotationKind::Layout && a.target && a.target->id == id) return &a;
    }
    return nullptr;
}

} // namespace

TEST(LiveReviewLayout, SamePartMergesIntoOneAnnotation_EG_LR_12) {
    Rig rig;
    Session s(rig.config("merge"), rig.deps());
    open(s);
    const Boundary bar = hp_bar();
    ASSERT_TRUE(s.apply_layout(bar, RectPx{20, 9, 461, 32}).has_value());  // dragging
    ASSERT_TRUE(s.commit_layout(bar, RectPx{12, 6, 461, 32}, "左上へ") == LayoutResult::Committed);
    ASSERT_TRUE(s.commit_layout(bar, RectPx{50, 50, 461, 32}, "") == LayoutResult::Committed);
    ASSERT_EQ(s.annotations().size(), std::size_t{1});
    const Annotation* a = layout_of(s, "hud/hp_bar");
    ASSERT_TRUE(a != nullptr);
    EXPECT_TRUE(*a->rect == normalize_rect(bar.rect, s.viewport()));            // first place kept
    EXPECT_TRUE(*a->to_rect == normalize_rect(RectPx{50, 50, 461, 32}, s.viewport()));
    EXPECT_EQ(a->note, std::string("左上へ"));  // an empty note keeps the earlier one
    ASSERT_TRUE(a->host.has_value());
    EXPECT_DOUBLE_EQ(a->host->from.x, 23.0);   // Boundary::host_rect before the first move
    EXPECT_DOUBLE_EQ(a->host->to.x, 25.0);     // apply()'s answer for the last move
    EXPECT_EQ(s.layout_override_count(), std::size_t{1});
}

TEST(LiveReviewLayout, BackAtTheOriginRemovesTheAnnotation) {
    Rig rig;
    Session s(rig.config("restore"), rig.deps());
    open(s);
    const Boundary bar = hp_bar();
    ASSERT_TRUE(s.commit_layout(bar, RectPx{12, 6, 461, 32}, "") == LayoutResult::Committed);
    ASSERT_TRUE(s.commit_layout(bar, bar.rect, "") == LayoutResult::Restored);
    EXPECT_TRUE(s.annotations().empty());
    EXPECT_EQ(s.layout_override_count(), std::size_t{0});
    EXPECT_TRUE(rig.layout.applied.empty());
}

TEST(LiveReviewLayout, RefusedApplyMakesNoAnnotation_EG_LR_10) {
    Rig rig;
    rig.layout.refuse = true;
    Session s(rig.config("refused"), rig.deps());
    open(s);
    EXPECT_FALSE(s.apply_layout(hp_bar(), RectPx{1, 1, 10, 10}).has_value());
    EXPECT_TRUE(s.commit_layout(hp_bar(), RectPx{1, 1, 10, 10}, "") == LayoutResult::Refused);
    EXPECT_TRUE(s.annotations().empty());
    EXPECT_EQ(s.layout_override_count(), std::size_t{0});
}

TEST(LiveReviewLayout, NotEditableTarget) {
    Rig rig;
    rig.layout.not_editable.insert("hud/hp_bar");
    Session s(rig.config("not_editable"), rig.deps());
    open(s);
    EXPECT_TRUE(s.commit_layout(hp_bar(), RectPx{1, 1, 10, 10}, "") == LayoutResult::NotEditable);
    EXPECT_EQ(rig.layout.apply_calls, 0);
}

TEST(LiveReviewLayout, AppliesWhilePaused_EG_LR_11) {
    Rig rig;
    Session s(rig.config("paused"), rig.deps());
    open(s);
    ASSERT_TRUE(rig.pause.is_paused());
    ASSERT_TRUE(s.apply_layout(hp_bar(), RectPx{5, 5, 10, 10}).has_value());
    EXPECT_TRUE(rig.layout.applied.count("hud/hp_bar") == 1);
}

TEST(LiveReviewLayout, DiscardRevertsEveryOverride) {
    Rig rig;
    Session s(rig.config("discard"), rig.deps());
    open(s);
    Boundary other = hp_bar();
    other.id = "hud/score";
    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{1, 1, 100, 10}, "") == LayoutResult::Committed);
    ASSERT_TRUE(s.commit_layout(other, RectPx{300, 1, 100, 10}, "") == LayoutResult::Committed);
    s.discard();
    EXPECT_TRUE(rig.layout.applied.empty());
    EXPECT_EQ(rig.layout.reverted.size(), std::size_t{2});
    EXPECT_EQ(s.layout_override_count(), std::size_t{0});
}

TEST(LiveReviewLayout, EraserRevertsTheLayout) {
    Rig rig;
    Session s(rig.config("eraser"), rig.deps());
    open(s);
    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{100, 100, 200, 50}, "") == LayoutResult::Committed);
    EXPECT_EQ(s.erase_at(PointPx{150, 100}, 3.0f), std::size_t{1});
    EXPECT_TRUE(s.annotations().empty());
    EXPECT_TRUE(rig.layout.applied.empty());
}

TEST(LiveReviewLayout, OverrideKeyIsSceneAndTarget) {
    Rig rig;
    Session s(rig.config("scene_key"), rig.deps());
    open(s, "01JHOME");
    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{1, 1, 100, 10}, "") == LayoutResult::Committed);
    ASSERT_TRUE(rig.layout.applied.count("hud/hp_bar") == 1);

    s.set_scene(SceneRef{"01JBATTLE", "", "Battle"});  // the same id in another scene is not affected
    EXPECT_TRUE(rig.layout.applied.count("hud/hp_bar") == 0);
    EXPECT_EQ(s.layout_override_count(), std::size_t{1});  // kept, not dropped
    EXPECT_TRUE(s.commit_layout(hp_bar(), RectPx{9, 9, 100, 10}, "") == LayoutResult::OtherScene);

    s.set_scene(SceneRef{"01JHOME", "", "Home"});  // back: applies again
    ASSERT_TRUE(rig.layout.applied.count("hud/hp_bar") == 1);
    EXPECT_FLOAT_EQ(rig.layout.applied["hud/hp_bar"].x, 1.0f);
}

TEST(LiveReviewLayout, LayoutShotDoesNotMoveSelectShots) {
    Rig rig;
    Session s(rig.config("layout_shot"), rig.deps(true));
    open(s);
    ASSERT_TRUE(s.add_select(RectPx{10, 10, 50, 50}, nullptr, "") == AddResult::Added);
    const std::uint32_t select_shot = s.annotations()[0].shot;
    rig.capture.deliver_all();
    s.tick(0.016f);
    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{1, 1, 100, 10}, "") == LayoutResult::Committed);
    const std::uint32_t layout_shot = layout_of(s, "hud/hp_bar")->shot;
    EXPECT_NE(layout_shot, select_shot);
    EXPECT_EQ(s.annotations()[0].shot, select_shot);
    EXPECT_TRUE(s.shots()[0].frame_image.has_value());  // the select shot keeps its frame

    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{2, 2, 100, 10}, "") == LayoutResult::Committed);
    EXPECT_EQ(layout_of(s, "hud/hp_bar")->shot, layout_shot);  // shared for the pause, retaken
    EXPECT_EQ(rig.capture.pending.size(), std::size_t{2});        // two takes of the layout shot

    ASSERT_TRUE(s.add_select(RectPx{10, 10, 50, 50}, nullptr, "") == AddResult::Added);
    EXPECT_NE(s.annotations().back().shot, select_shot);  // after a layout move: a new shot
    EXPECT_EQ(s.shots().size(), std::size_t{3});
}

TEST(LiveReviewLayout, NotSentByDefault) {
    Rig rig;
    Session s(rig.config("not_sent"), rig.deps());
    open(s);
    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{1, 1, 100, 10}, "") == LayoutResult::Committed);
    EXPECT_TRUE(s.submit() == SubmitResult::NothingToSend);
    ASSERT_TRUE(s.add_select(RectPx{10, 10, 50, 50}, nullptr, "") == AddResult::Added);
    ASSERT_TRUE(s.submit() == SubmitResult::Queued);
    s.tick(0.016f);
    ASSERT_EQ(rig.transport.requests.size(), std::size_t{1});
    EXPECT_TRUE(rig.transport.requests[0].body.find("\"layout\"") == std::string::npos);
    EXPECT_EQ(s.annotations().size(), std::size_t{1});  // the unsent layout annotation stays
    EXPECT_EQ(s.layout_override_count(), std::size_t{1});
}

TEST(LiveReviewLayout, SentWhenEnabledWithHost) {
    Rig rig;
    Session s(rig.config("sent", true), rig.deps());
    open(s);
    ASSERT_TRUE(s.commit_layout(hp_bar(), RectPx{12, 6, 461, 32}, "寄せる") == LayoutResult::Committed);
    ASSERT_TRUE(s.submit() == SubmitResult::Queued);
    s.tick(0.016f);
    ASSERT_EQ(rig.transport.requests.size(), std::size_t{1});
    const std::string& body = rig.transport.requests[0].body;
    EXPECT_TRUE(body.find("\"kind\":\"layout\"") != std::string::npos);
    EXPECT_TRUE(body.find("\"rect\":[230,90,4610,320],\"toRect\":[120,60,4610,320]") != std::string::npos);
    EXPECT_TRUE(body.find("\"host\":{\"unit\":\"px\",\"from\":[23,9,461,32],\"to\":[6,3,230.5,16]}") != std::string::npos);
    EXPECT_EQ(s.layout_override_count(), std::size_t{1});  // overrides stay after a submit (§17.2)
}
