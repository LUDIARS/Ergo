// Links against ergo_world_time_dummy: the disabled build cannot pause and
// passes real time through unchanged.

#include "ergo/world_time/world_time.h"

#include "gtest/gtest.h"

using ergo::world_time::Engine;
using ergo::world_time::Phase;

TEST(WorldTimeDummy, acquire_pause_returns_invalid_token) {
    auto& e = Engine::instance();
    EXPECT_EQ(e.acquire_pause("review"), 0u);
    EXPECT_FALSE(e.is_paused());
    EXPECT_EQ(e.pause_count(), 0u);
    e.release_pause(0);   // no-op
    e.release_pause(1);
    EXPECT_FALSE(e.is_paused());
}

TEST(WorldTimeDummy, advance_passes_real_time_through) {
    auto& e = Engine::instance();
    e.acquire_pause("review");
    e.hit_stop(1.0f);
    const auto ft = e.advance(0.016f);
    EXPECT_FLOAT_EQ(ft.real_dt, 0.016f);
    EXPECT_FLOAT_EQ(ft.world_dt, 0.016f);
    EXPECT_FLOAT_EQ(ft.time_scale, 1.0f);
    EXPECT_FALSE(ft.paused);
    EXPECT_FLOAT_EQ(e.update(0.02f), 0.02f);
    EXPECT_FLOAT_EQ(e.advance(-1.0f).world_dt, 0.0f);
    EXPECT_EQ(e.current_phase(), Phase::None);
    EXPECT_FLOAT_EQ(e.current_time_scale(), 1.0f);
    EXPECT_FLOAT_EQ(e.effect_time_scale(), 1.0f);
}

TEST(WorldTimeDummy, world_time_seconds_follows_world_dt) {
    auto& e = Engine::instance();
    const double start = e.world_time_seconds();
    e.advance(0.25f);
    e.advance(-1.0f);
    e.update(0.25f);
    EXPECT_NEAR(e.world_time_seconds() - start, 0.5, 1e-6);
}
