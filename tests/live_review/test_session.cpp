// Session: pause requests (EG-LR-1, auto pause), input block on every way out (EG-LR-4, §5.5), EG-LR-2,
// EG-LR-6, shots and capture time-out (§5.2, §6.3), jump, disabled sessions (§11).
#include <string>

#include "ergo/io/file.h"
#include "ergo/live_review/session.h"
#include "ergo/world_time/world_time.h"
#include "fakes.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

namespace {

struct Rig {
    FakePause                     pause;
    FakeGate                      gate;
    FakeTransport                 transport;
    FakeCapture                   capture;
    FakeEncoder                   encoder;
    FakeJump                      jump;
    std::shared_ptr<InlineRunner> runner = std::make_shared<InlineRunner>();

    Config config(const std::string& name) {
        Config c;
        c.enabled       = true;
        c.praeforma_url = "https://pf.example.com";
        c.project_id    = "proj";
        c.storage_dir   = fresh_dir(name);
        c.app_name      = "Test";
        return c;
    }
    SessionDeps deps(bool with_gate = true, bool with_capture = false) {
        SessionDeps d;
        d.pause       = &pause;
        d.input_gate  = with_gate ? &gate : nullptr;
        d.transport   = &transport;
        d.capture     = with_capture ? &capture : nullptr;
        d.encoder     = &encoder;
        d.jump        = &jump;
        d.runner      = runner;
        d.new_uuid    = counting_uuid();
        d.now_iso8601 = [] { return std::string("2026-12-22T00:00:00.000Z"); };
        return d;
    }
};

const RectPx kRect{10, 10, 20, 20};

} // namespace

TEST(LiveReviewSession, AutoPauseTakesAndReleasesItsOwnRequest) {
    Rig rig;
    Session s(rig.config("auto_pause"), rig.deps());
    s.enter_redline();
    EXPECT_TRUE(rig.pause.is_paused());
    EXPECT_TRUE(s.status().redline);
    s.exit_redline();
    EXPECT_FALSE(rig.pause.is_paused());
}

TEST(LiveReviewSession, AutoPauseOffKeepsRunning) {
    Rig rig;
    Config c = rig.config("auto_pause_off");
    c.auto_pause_on_redline = false;
    Session s(c, rig.deps());
    s.enter_redline();
    EXPECT_FALSE(rig.pause.is_paused());
    EXPECT_TRUE(rig.gate.blocked);  // §5.5: input stops even when the game keeps running
    s.exit_redline();
    s.set_auto_pause(true);
    s.enter_redline();
    EXPECT_TRUE(rig.pause.is_paused());
}

TEST(LiveReviewSession, UserPauseSurvivesRedline_EG_LR_1) {
    Rig rig;
    Session s(rig.config("user_pause"), rig.deps());
    ASSERT_TRUE(s.set_user_paused(true));
    s.enter_redline();
    EXPECT_EQ(rig.pause.pause_count(), std::size_t{2});
    s.exit_redline();
    EXPECT_TRUE(rig.pause.is_paused());  // still stopped by the pause button
    EXPECT_TRUE(s.status().paused_by_user);
    s.set_user_paused(false);
    EXPECT_FALSE(rig.pause.is_paused());
}

TEST(LiveReviewSession, OthersRequestsAreNeverReleased) {
    Rig rig;
    const std::uint32_t other = rig.pause.acquire("host");
    Session s(rig.config("others"), rig.deps());
    s.enter_redline();
    EXPECT_TRUE(s.status().paused_by_others);
    s.close();
    EXPECT_TRUE(rig.pause.held.count(other) == 1);
    EXPECT_TRUE(rig.pause.is_paused());
}

TEST(LiveReviewSession, CannotPauseIsReported) {
    Rig rig;
    rig.pause.can_pause = false;  // the disabled world_time build returns token 0
    Session s(rig.config("cannot_pause"), rig.deps());
    EXPECT_FALSE(s.set_user_paused(true));
    EXPECT_FALSE(s.status().can_pause);
}

TEST(LiveReviewSession, InputBlockLiftedOnEveryWayOut_EG_LR_4) {
    Rig rig;
    {
        Session s(rig.config("gate_exit"), rig.deps());
        s.enter_redline();
        EXPECT_TRUE(rig.gate.blocked);
        s.exit_redline();
        EXPECT_FALSE(rig.gate.blocked);

        s.enter_redline();
        s.discard();
        EXPECT_FALSE(rig.gate.blocked);

        s.enter_redline();
        s.close();
        EXPECT_FALSE(rig.gate.blocked);

        s.set_viewport(Viewport{100, 100, 1.0f});
        s.enter_redline();
        ASSERT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::Added);
        ASSERT_TRUE(s.submit() == SubmitResult::Queued);
        EXPECT_FALSE(rig.gate.blocked);
        EXPECT_FALSE(s.in_redline());

        s.enter_redline();
        EXPECT_TRUE(rig.gate.blocked);
    }
    EXPECT_FALSE(rig.gate.blocked);  // the session's destruction
    EXPECT_FALSE(rig.pause.is_paused());
}

TEST(LiveReviewSession, NoInputGateIsAState) {
    Rig rig;
    Session s(rig.config("no_gate"), rig.deps(false));
    s.enter_redline();
    EXPECT_FALSE(s.status().input_gate_available);  // "このアプリは機器の入力を止められません"
    EXPECT_TRUE(s.status().redline);
}

TEST(LiveReviewSession, SubmitNeedsAnAnnotation_EG_LR_2) {
    Rig rig;
    Session s(rig.config("no_annotation"), rig.deps());
    s.enter_redline();
    EXPECT_TRUE(s.submit() == SubmitResult::NoAnnotations);
    EXPECT_TRUE(rig.transport.requests.empty());
}

TEST(LiveReviewSession, ExitKeepsAnnotations_DiscardDrops_EG_LR_6) {
    Rig rig;
    Session s(rig.config("keep"), rig.deps());
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    ASSERT_TRUE(s.add_select(kRect, nullptr, "a") == AddResult::Added);
    s.exit_redline();
    EXPECT_EQ(s.annotations().size(), std::size_t{1});
    s.enter_redline();
    s.discard();
    EXPECT_TRUE(s.annotations().empty());
    EXPECT_TRUE(s.shots().empty());
}

TEST(LiveReviewSession, AnnotationsOnlyInRedline) {
    Rig rig;
    Session s(rig.config("outside"), rig.deps());
    s.set_viewport(Viewport{100, 100, 1.0f});
    EXPECT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::NotInRedline);
    EXPECT_FALSE(s.begin_stroke(PointPx{1, 1}));
}

TEST(LiveReviewSession, PenGroupsStrokesIntoOneAnnotation) {
    Rig rig;
    Session s(rig.config("pen"), rig.deps());
    s.set_viewport(Viewport{1000, 1000, 1.0f});
    s.enter_redline();
    for (int k = 0; k < 2; ++k) {  // an × is two strokes
        ASSERT_TRUE(s.begin_stroke(PointPx{100, 100 + 100.0f * k}));
        for (int i = 1; i <= 50; ++i) s.extend_stroke(PointPx{100.0f + i * 2, 100.0f + 100.0f * k + (k ? -i * 2.0f : i * 2.0f)});
        ASSERT_TRUE(s.end_stroke());
    }
    EXPECT_EQ(s.pending_strokes(), std::size_t{2});
    ASSERT_TRUE(s.commit_pen("x") == AddResult::Added);
    ASSERT_EQ(s.annotations().size(), std::size_t{1});
    EXPECT_EQ(s.annotations()[0].strokes.size(), std::size_t{2});
    EXPECT_EQ(s.annotations()[0].strokes[0].size(), std::size_t{4});  // a straight line: 2 points
    EXPECT_TRUE(s.commit_pen("") == AddResult::Empty);
}

TEST(LiveReviewSession, EraserRemovesStrokesAndFrames) {
    Rig rig;
    Session s(rig.config("eraser"), rig.deps());
    s.set_viewport(Viewport{1000, 1000, 1.0f});
    s.enter_redline();
    ASSERT_TRUE(s.add_select(RectPx{100, 100, 100, 100}, nullptr, "") == AddResult::Added);
    s.begin_stroke(PointPx{500, 500});
    s.extend_stroke(PointPx{600, 500});
    s.end_stroke();
    s.begin_stroke(PointPx{500, 700});
    s.extend_stroke(PointPx{600, 700});
    s.end_stroke();
    ASSERT_TRUE(s.commit_pen("") == AddResult::Added);

    EXPECT_EQ(s.erase_at(PointPx{150, 150}, 5.0f), std::size_t{0});  // inside the frame, not on it
    EXPECT_EQ(s.erase_at(PointPx{150, 101}, 5.0f), std::size_t{1});
    EXPECT_EQ(s.annotations().size(), std::size_t{1});
    EXPECT_EQ(s.erase_at(PointPx{550, 502}, 5.0f), std::size_t{1});
    EXPECT_EQ(s.annotations()[0].strokes.size(), std::size_t{1});
    EXPECT_EQ(s.erase_at(PointPx{550, 699}, 5.0f), std::size_t{1});
    EXPECT_TRUE(s.annotations().empty());  // 0 strokes: the annotation goes
    EXPECT_TRUE(s.shots().empty());
}

TEST(LiveReviewSession, PausedAnnotationsShareAShot_RunningOnesDoNot) {
    Rig rig;
    Config c = rig.config("shots");
    c.auto_pause_on_redline = false;
    Session s(c, rig.deps());
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    s.add_select(kRect, nullptr, "");
    s.add_select(kRect, nullptr, "");
    EXPECT_EQ(s.shots().size(), std::size_t{2});  // running: one shot each
    s.set_user_paused(true);
    s.add_select(kRect, nullptr, "");
    s.add_select(kRect, nullptr, "");
    EXPECT_EQ(s.shots().size(), std::size_t{3});  // paused: shared
    s.set_user_paused(false);
    s.tick(0.016f);
    s.set_user_paused(true);
    s.tick(0.016f);
    s.add_select(kRect, nullptr, "");
    EXPECT_EQ(s.shots().size(), std::size_t{4});  // a new pause: a new shot
}

TEST(LiveReviewSession, EightShotsAtMost) {
    Rig rig;
    Config c = rig.config("shot_limit");
    c.auto_pause_on_redline = false;
    Session s(c, rig.deps());
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    for (int i = 0; i < 8; ++i) ASSERT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::Added);
    EXPECT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::ShotLimit);
}

TEST(LiveReviewSession, CaptureTimeoutAndPendingSubmit) {
    Rig rig;
    Session s(rig.config("capture"), rig.deps(true, true));
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    ASSERT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::Added);
    EXPECT_TRUE(s.status().capture_pending);
    EXPECT_TRUE(s.submit() == SubmitResult::CapturePending);  // "撮影中"
    s.tick(1.0f);
    EXPECT_TRUE(s.status().capture_pending);
    s.tick(1.01f);  // 2 s without a frame: no image
    EXPECT_FALSE(s.status().capture_pending);
    rig.capture.deliver_all();  // too late: ignored
    s.tick(0.016f);
    EXPECT_FALSE(s.shots()[0].frame_image.has_value());
    ASSERT_TRUE(s.submit() == SubmitResult::Queued);
    s.tick(0.016f);
    ASSERT_EQ(rig.transport.requests.size(), std::size_t{1});
    EXPECT_TRUE(rig.transport.requests[0].body.find("\"image\"") == std::string::npos);
}

TEST(LiveReviewSession, CapturedFrameIsDownscaledAndEncoded) {
    Rig rig;
    Session s(rig.config("capture_ok"), rig.deps(true, true));
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    ASSERT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::Added);
    rig.capture.deliver_all(2560, 1440);
    s.tick(0.016f);
    ASSERT_TRUE(s.shots()[0].frame_image.has_value());
    EXPECT_EQ(s.shots()[0].frame_image->width, 1280);  // long side 1280 px
    EXPECT_EQ(s.shots()[0].frame_image->height, 720);
    ASSERT_TRUE(s.submit() == SubmitResult::Queued);
    s.tick(0.016f);
    EXPECT_TRUE(rig.transport.requests[0].body.find("\"contentType\":\"image/jpeg\"") != std::string::npos);
    EXPECT_EQ(rig.encoder.mark_counts[0], std::size_t{1});
}

TEST(LiveReviewSession, OversizedImageIsRetriedAtHalfThenDropped) {
    Rig rig;
    rig.encoder.sizes = {2 * 1024 * 1024, 2 * 1024 * 1024};
    Session s(rig.config("capture_big"), rig.deps(true, true));
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    ASSERT_TRUE(s.add_select(kRect, nullptr, "") == AddResult::Added);
    rig.capture.deliver_all(1280, 720);
    s.tick(0.016f);
    ASSERT_TRUE(s.submit() == SubmitResult::Queued);
    ASSERT_EQ(rig.encoder.widths.size(), std::size_t{2});
    EXPECT_EQ(rig.encoder.widths[1], 640);  // the long side halved, once
    s.tick(0.016f);
    EXPECT_TRUE(rig.transport.requests[0].body.find("\"image\"") == std::string::npos);
}

TEST(LiveReviewSession, JumpKeepsPauseAndMovesScene) {
    Rig rig;
    Session s(rig.config("jump"), rig.deps());
    ASSERT_TRUE(s.set_user_paused(true));
    ASSERT_TRUE(s.jump("title"));
    EXPECT_TRUE(rig.pause.is_paused());
    EXPECT_EQ(s.scene().layout_id, std::string("01JTITLE"));
    ASSERT_TRUE(s.jump("stage2"));  // no layout id: the scene stays
    EXPECT_EQ(s.scene().layout_id, std::string("01JTITLE"));
    EXPECT_FALSE(s.jump("missing"));
}

TEST(LiveReviewSession, DisabledAllocatesNothing) {
    Rig rig;
    Config c = rig.config("disabled");
    c.enabled = false;
    Session s(c, rig.deps());
    s.enter_redline();
    EXPECT_FALSE(rig.gate.blocked);
    EXPECT_FALSE(rig.pause.is_paused());
    EXPECT_TRUE(s.submit() == SubmitResult::Disabled);
    s.tick(0.016f);
    EXPECT_FALSE(ergo::io::exists(c.storage_dir + "/outbox"));
    EXPECT_TRUE(rig.transport.requests.empty());
}

TEST(LiveReviewSession, NotConfiguredKeepsAnnotations) {
    Rig rig;
    Config c = rig.config("not_configured");
    c.praeforma_url = "http://pf.example.com";  // http to a non-loopback host (§11)
    Session s(c, rig.deps());
    s.set_viewport(Viewport{100, 100, 1.0f});
    s.enter_redline();
    s.add_select(kRect, nullptr, "");
    EXPECT_TRUE(s.submit() == SubmitResult::NotConfigured);
    EXPECT_EQ(s.annotations().size(), std::size_t{1});
}

TEST(LiveReviewSession, WorldTimeEngineIsTheDefaultPauseSource) {
    Rig rig;
    Config c = rig.config("world_time");
    SessionDeps d = rig.deps();
    d.pause = nullptr;
    auto& engine = ergo::world_time::Engine::instance();
    const std::size_t before = engine.pause_count();
    {
        Session s(c, d);
        s.enter_redline();
        EXPECT_EQ(engine.pause_count(), before + 1);
        EXPECT_FLOAT_EQ(engine.advance(0.016f).world_dt, 0.0f);
    }
    EXPECT_EQ(engine.pause_count(), before);
}
