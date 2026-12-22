#include "ergo/world_time/world_time.h"

#include "gtest/gtest.h"

#include <cmath>
#include <string>
#include <vector>

using ergo::world_time::Engine;
using ergo::world_time::Ease;
using ergo::world_time::Phase;
using ergo::world_time::ITimeScaleTarget;

namespace {

class CapturingTarget : public ITimeScaleTarget {
public:
    void on_time_scale_update(float ts) override {
        last_scale = ts;
        ++calls;
    }
    float last_scale = -1.0f;
    int   calls      = 0;
};

class WorldTimeTest : public ::testing::Test {
protected:
    void SetUp() override {
        // Singleton state can leak across tests; reset.
        Engine::instance().force_stop();
    }
    void TearDown() override {
        Engine::instance().force_stop();
    }
};

bool near_eq(float a, float b, float eps = 1e-4f) {
    return std::fabs(a - b) <= eps;
}

} // namespace

// --- idle / no effect --------------------------------------------------------

TEST_F(WorldTimeTest, idle_returns_dt_unchanged) {
    auto& e = Engine::instance();
    EXPECT_EQ(e.current_phase(), Phase::None);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 1.0f));
    EXPECT_TRUE(near_eq(e.update(0.016f), 0.016f));
}

// --- HitStop -----------------------------------------------------------------

TEST_F(WorldTimeTest, hit_stop_freezes_then_releases) {
    auto& e = Engine::instance();
    e.hit_stop(0.1f);
    EXPECT_TRUE(e.is_hit_stop());

    EXPECT_TRUE(near_eq(e.update(0.05f), 0.0f));
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.0f));
    EXPECT_TRUE(e.is_hit_stop());

    // remaining was 0.05; decrement by 0.06 → expires this frame.
    // Semantics: the expiring frame is the release frame (returns full dt).
    EXPECT_TRUE(near_eq(e.update(0.06f), 0.06f));
    EXPECT_FALSE(e.is_hit_stop());
    EXPECT_EQ(e.current_phase(), Phase::None);

    // Subsequent frames pass through normally.
    EXPECT_TRUE(near_eq(e.update(0.02f), 0.02f));
}

TEST_F(WorldTimeTest, new_hit_stop_overrides_previous) {
    auto& e = Engine::instance();
    e.hit_stop(1.0f);   // long
    e.update(0.5f);     // half consumed
    e.hit_stop(0.05f);  // override with short
    e.update(0.04f);
    EXPECT_TRUE(e.is_hit_stop());
    e.update(0.02f);   // 0.05 - 0.04 - 0.02 < 0 -> end
    EXPECT_FALSE(e.is_hit_stop());
}

TEST_F(WorldTimeTest, hit_stop_zero_duration_is_noop) {
    auto& e = Engine::instance();
    e.hit_stop(0.0f);
    EXPECT_FALSE(e.is_hit_stop());
    EXPECT_EQ(e.current_phase(), Phase::None);
}

// --- HitSlow phases ----------------------------------------------------------

TEST_F(WorldTimeTest, hit_slow_three_phase_curve_linear) {
    auto& e = Engine::instance();
    // duration 1.0, hold 0.4, transition = 0.3 each.
    // Linear ease so we can predict scale at sample points.
    e.hit_slow(/*duration*/ 1.0f,
               /*center_weight*/ 0.0f,
               /*center_time_scale*/ 0.2f,
               /*center_hold_time*/ 0.4f,
               Ease::Linear);

    // t=0.15 (mid In): lerp(1.0, 0.2, 0.5) = 0.6
    e.update(0.15f);
    EXPECT_EQ(e.current_phase(), Phase::HitSlowIn);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.6f, 1e-3f));

    // t=0.45 (mid Loop): 0.2
    e.update(0.30f);
    EXPECT_EQ(e.current_phase(), Phase::HitSlowLoop);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.2f, 1e-3f));

    // t=0.85 (mid Out): lerp(0.2, 1.0, 0.5) = 0.6
    e.update(0.40f);
    EXPECT_EQ(e.current_phase(), Phase::HitSlowOut);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.6f, 1e-3f));

    // After total duration -> back to None / 1.0.
    e.update(0.20f);
    EXPECT_EQ(e.current_phase(), Phase::None);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 1.0f));
}

TEST_F(WorldTimeTest, hit_slow_pure_hold_when_hold_equals_duration) {
    auto& e = Engine::instance();
    e.hit_slow(0.2f, 0.0f, 0.5f, 0.2f, Ease::Linear);
    e.update(0.05f);
    EXPECT_EQ(e.current_phase(), Phase::HitSlowLoop);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.5f));
}

// --- force_stop --------------------------------------------------------------

TEST_F(WorldTimeTest, force_stop_clears_immediately) {
    auto& e = Engine::instance();
    CapturingTarget t;
    e.register_target(&t);

    e.hit_stop(1.0f);
    e.update(0.1f);
    EXPECT_TRUE(near_eq(t.last_scale, 0.0f));

    e.force_stop();
    EXPECT_EQ(e.current_phase(), Phase::None);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 1.0f));
    EXPECT_TRUE(near_eq(t.last_scale, 1.0f));   // notified once with 1.0

    e.unregister_target(&t);
}

// --- observer ----------------------------------------------------------------

TEST_F(WorldTimeTest, observer_receives_scale_each_update) {
    auto& e = Engine::instance();
    CapturingTarget t;
    e.register_target(&t);

    e.hit_stop(0.05f);
    e.update(0.01f);
    EXPECT_TRUE(near_eq(t.last_scale, 0.0f));
    EXPECT_EQ(t.calls, 1);

    e.update(0.05f);    // ends stop
    EXPECT_TRUE(near_eq(t.last_scale, 1.0f));
    EXPECT_EQ(t.calls, 2);

    e.unregister_target(&t);
}

TEST_F(WorldTimeTest, register_dedup) {
    auto& e = Engine::instance();
    CapturingTarget t;
    e.register_target(&t);
    e.register_target(&t);
    e.register_target(&t);
    EXPECT_EQ(e.target_count(), 1u);
    e.unregister_target(&t);
}

TEST_F(WorldTimeTest, unregister_unknown_is_noop) {
    auto& e = Engine::instance();
    CapturingTarget t;
    e.unregister_target(&t);   // never registered
    EXPECT_EQ(e.target_count(), 0u);
}

TEST_F(WorldTimeTest, null_target_register_is_ignored) {
    auto& e = Engine::instance();
    e.register_target(nullptr);
    EXPECT_EQ(e.target_count(), 0u);
}

// --- pause requests (EG-WT-1..5) ---------------------------------------------

namespace {

/// Releases every token it handed out so the singleton is clean for the next
/// test even when an expectation fails midway.
class PauseTest : public WorldTimeTest {
protected:
    ergo::world_time::PauseToken acquire(const char* reason) {
        auto t = Engine::instance().acquire_pause(reason);
        held_.push_back(t);
        return t;
    }
    void TearDown() override {
        for (auto t : held_) Engine::instance().release_pause(t);
        WorldTimeTest::TearDown();
    }

private:
    std::vector<ergo::world_time::PauseToken> held_;
};

} // namespace

TEST_F(PauseTest, no_request_advance_matches_update) {
    auto& e = Engine::instance();
    EXPECT_FALSE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 0u);
    const auto ft = e.advance(0.016f);
    EXPECT_TRUE(near_eq(ft.real_dt, 0.016f));
    EXPECT_TRUE(near_eq(ft.world_dt, 0.016f));
    EXPECT_TRUE(near_eq(ft.time_scale, 1.0f));
    EXPECT_FALSE(ft.paused);
    EXPECT_TRUE(near_eq(e.effect_time_scale(), 1.0f));
}

TEST_F(PauseTest, paused_advance_returns_zero_world_dt) {
    auto& e = Engine::instance();
    const auto t = acquire("review");
    EXPECT_NE(t, 0u);
    EXPECT_TRUE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 1u);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.0f));
    EXPECT_TRUE(near_eq(e.effect_time_scale(), 1.0f));

    const auto ft = e.advance(0.016f);
    EXPECT_TRUE(near_eq(ft.real_dt, 0.016f));
    EXPECT_TRUE(near_eq(ft.world_dt, 0.0f));
    EXPECT_TRUE(near_eq(ft.time_scale, 0.0f));
    EXPECT_TRUE(ft.paused);
    EXPECT_TRUE(near_eq(e.update(0.016f), 0.0f));

    e.release_pause(t);
    EXPECT_FALSE(e.is_paused());
    EXPECT_TRUE(near_eq(e.update(0.016f), 0.016f));
}

TEST_F(PauseTest, negative_real_dt_is_clamped_while_paused) {
    auto& e = Engine::instance();
    acquire("review");
    const auto ft = e.advance(-1.0f);
    EXPECT_TRUE(near_eq(ft.real_dt, 0.0f));
    EXPECT_TRUE(near_eq(ft.world_dt, 0.0f));
}

TEST_F(PauseTest, hit_stop_is_frozen_while_paused_and_resumes) {
    auto& e = Engine::instance();
    e.hit_stop(0.1f);
    EXPECT_TRUE(near_eq(e.update(0.05f), 0.0f));   // remaining 0.05

    const auto t = acquire("review");
    for (int i = 0; i < 10; ++i) e.advance(0.05f);  // 0.5 s of real time
    EXPECT_TRUE(e.is_hit_stop());                   // remaining not consumed
    EXPECT_EQ(e.current_phase(), Phase::HitStopActive);
    EXPECT_TRUE(near_eq(e.effect_time_scale(), 0.0f));
    e.release_pause(t);

    // Continues from remaining 0.05: one more 0.04 frame stays frozen,
    // the next one releases.
    EXPECT_TRUE(near_eq(e.update(0.04f), 0.0f));
    EXPECT_TRUE(e.is_hit_stop());
    EXPECT_TRUE(near_eq(e.update(0.02f), 0.02f));
    EXPECT_FALSE(e.is_hit_stop());
}

TEST_F(PauseTest, hit_slow_is_frozen_while_paused_and_resumes) {
    auto& e = Engine::instance();
    // duration 1.0, hold 0.4, transition 0.3 each, linear.
    e.hit_slow(1.0f, 0.0f, 0.2f, 0.4f, Ease::Linear);
    e.update(0.15f);   // elapsed 0.15, mid In: 0.6
    EXPECT_TRUE(near_eq(e.effect_time_scale(), 0.6f, 1e-3f));

    const auto t = acquire("review");
    for (int i = 0; i < 20; ++i) e.advance(0.1f);   // 2 s real, longer than the effect
    EXPECT_EQ(e.current_phase(), Phase::HitSlowIn);
    EXPECT_TRUE(near_eq(e.effect_time_scale(), 0.6f, 1e-3f));
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.0f));
    e.release_pause(t);

    // Elapsed resumes from 0.15: +0.30 -> 0.45 (mid Loop).
    e.update(0.30f);
    EXPECT_EQ(e.current_phase(), Phase::HitSlowLoop);
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.2f, 1e-3f));
}

TEST_F(PauseTest, requests_are_independent) {
    auto& e = Engine::instance();
    const auto a = acquire("review");
    const auto b = acquire("debugger");
    EXPECT_NE(a, b);
    EXPECT_EQ(e.pause_count(), 2u);

    e.release_pause(a);
    EXPECT_TRUE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 1u);

    e.release_pause(a);   // idempotent: must not release b
    EXPECT_TRUE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 1u);

    e.release_pause(0);   // invalid token: no-op
    e.release_pause(0xFFFFFFFFu);
    EXPECT_EQ(e.pause_count(), 1u);

    e.release_pause(b);
    EXPECT_FALSE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 0u);
}

TEST_F(PauseTest, long_reason_is_accepted) {
    auto& e = Engine::instance();
    const std::string reason(300, 'x');
    const auto t = acquire(reason.c_str());
    EXPECT_NE(t, 0u);
    EXPECT_TRUE(e.is_paused());
}

TEST_F(PauseTest, force_stop_keeps_pause_requests) {
    auto& e = Engine::instance();
    acquire("review");
    e.hit_stop(1.0f);
    e.force_stop();
    EXPECT_EQ(e.current_phase(), Phase::None);
    EXPECT_TRUE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 1u);
    EXPECT_TRUE(near_eq(e.effect_time_scale(), 1.0f));
    EXPECT_TRUE(near_eq(e.current_time_scale(), 0.0f));
}

TEST_F(PauseTest, force_stop_while_paused_notifies_zero) {
    auto& e = Engine::instance();
    CapturingTarget t;
    e.register_target(&t);

    e.hit_slow(1.0f, 0.0f, 0.2f, 0.4f, Ease::Linear);
    acquire("review");
    e.force_stop();
    EXPECT_EQ(t.calls, 1);
    EXPECT_TRUE(near_eq(t.last_scale, 0.0f));   // never 1.0 while paused

    e.unregister_target(&t);
}

TEST_F(PauseTest, observer_receives_effective_scale_while_paused) {
    auto& e = Engine::instance();
    CapturingTarget t;
    e.register_target(&t);

    const auto token = acquire("review");
    e.advance(0.016f);
    EXPECT_EQ(t.calls, 1);
    EXPECT_TRUE(near_eq(t.last_scale, 0.0f));

    e.release_pause(token);
    e.advance(0.016f);
    EXPECT_EQ(t.calls, 2);
    EXPECT_TRUE(near_eq(t.last_scale, 1.0f));

    e.unregister_target(&t);
}

TEST_F(PauseTest, world_time_seconds_accumulates_world_dt_only) {
    auto& e = Engine::instance();
    const double start = e.world_time_seconds();

    e.advance(0.5f);
    EXPECT_NEAR(e.world_time_seconds() - start, 0.5, 1e-6);

    const auto t = acquire("review");
    e.advance(1.0f);
    e.advance(-1.0f);
    EXPECT_NEAR(e.world_time_seconds() - start, 0.5, 1e-6);   // no growth while paused
    e.release_pause(t);

    e.hit_slow(1.0f, 0.0f, 0.5f, 1.0f, Ease::Linear);   // pure hold at 0.5
    const auto ft = e.advance(0.2f);
    EXPECT_TRUE(near_eq(ft.world_dt, 0.1f));
    EXPECT_NEAR(e.world_time_seconds() - start, 0.6, 1e-6);

    e.advance(-1.0f);   // negative real dt never decreases it
    EXPECT_NEAR(e.world_time_seconds() - start, 0.6, 1e-6);
}
