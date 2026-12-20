// The mandatory regression test of ANA Track B (spec/module/scenario.md).
//
// The landing game has four modules. A build that detects landings one tick late (physics config
// landing_detect_delay_ticks = 1) still passes every module's own unit test below — physics still lands
// exactly once and rests on the ground, audio still thuds on "landed", visual still puts dust where the body
// touches, score still counts. Only the integration shows the bug: in the recorded scenario, sound, dust and
// points fall on the same tick, and in the shifted build the dust comes a tick before the rest.
#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "ergo/scenario/replay.h"
#include "ergo/scenario/scenario_json.h"
#include "landing/landing_game.h"
#include "landing/landing_session.h"

#ifndef ERGO_SCENARIO_LANDING_GOLDEN
#define ERGO_SCENARIO_LANDING_GOLDEN ""
#endif

using namespace ergo::scenario;
using namespace ergo::scenario::landing;

namespace {

constexpr std::uint32_t kCorrect = 0;
constexpr std::uint32_t kShifted = 1;

PhysicsConfig build(std::uint32_t detect_delay) {
    PhysicsConfig config;
    config.landing_detect_delay_ticks = detect_delay;
    return config;
}

/// Collects events for the module unit tests.
class ListSink final : public EventSink {
public:
    void emit(const std::string& module, const std::string& event, double value) override {
        events.push_back(GameEvent{0, module, event, value});
    }
    std::vector<GameEvent> events;
};

std::string read_file(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

Scenario golden_scenario() {
    Scenario    scenario;
    std::string error;
    if (!read_scenario(read_file(ERGO_SCENARIO_LANDING_GOLDEN), scenario, error)) {
        std::printf("  cannot read %s: %s\n", ERGO_SCENARIO_LANDING_GOLDEN, error.c_str());
    }
    return scenario;
}

/// The first tick of `module`'s `event` in `events`, 0 when there is none.
std::uint64_t first_tick_of(const std::vector<GameEvent>& events, const std::string& module, const std::string& event) {
    for (const GameEvent& candidate : events) {
        if (candidate.module == module && candidate.event == event) {
            return candidate.tick;
        }
    }
    return 0;
}

/// Physics unit check: a jump lands exactly once, within `limit` ticks, and the body rests on the ground.
bool physics_lands_once(std::uint32_t detect_delay, int limit) {
    LandingPhysics physics(build(detect_delay));
    Body           body;
    Rng            rng{42};
    int            landings = 0;
    physics.step(body, true, rng);
    for (int tick = 0; tick < limit; ++tick) {
        for (const PhysicsEvent& event : physics.step(body, false, rng)) {
            landings += event.event == "landed" ? 1 : 0;
        }
    }
    return landings == 1 && body.grounded && body.y == 0.0 && body.vy == 0.0;
}

} // namespace

// ---- every module's own unit test passes in both builds ----

TEST(LandingUnit, PhysicsLandsOnceAndRests_CorrectBuild) { EXPECT_TRUE(physics_lands_once(kCorrect, 200)); }

TEST(LandingUnit, PhysicsLandsOnceAndRests_ShiftedBuild) { EXPECT_TRUE(physics_lands_once(kShifted, 200)); }

TEST(LandingUnit, PhysicsReportsTheImpactSpeed) {
    for (std::uint32_t delay : {kCorrect, kShifted}) {
        LandingPhysics physics(build(delay));
        Body           body;
        Rng            rng{7};
        double         jump = 0.0;
        double         impact = -1.0;
        for (int tick = 0; tick < 200; ++tick) {
            for (const PhysicsEvent& event : physics.step(body, tick == 0, rng)) {
                jump   = event.event == "jump" ? event.value : jump;
                impact = event.event == "landed" ? event.value : impact;
            }
        }
        EXPECT_GT(jump, 0.0);
        EXPECT_NEAR(impact, jump, 0.06);  // falls back about as fast as it left (within one gravity step)
    }
}

TEST(LandingUnit, PhysicsIgnoresAJumpInTheAir) {
    LandingPhysics physics(build(kCorrect));
    Body           body;
    Rng            rng{1};
    physics.step(body, true, rng);
    const auto again = physics.step(body, true, rng);
    EXPECT_TRUE(again.empty());
}

TEST(LandingUnit, AudioThudsOnLanded) {
    ListSink sink;
    LandingAudio{}.on_physics({{"jump", 1.0}, {"landed", 1.2}}, sink);
    ASSERT_EQ(sink.events.size(), 1u);
    EXPECT_EQ(sink.events[0].module, std::string("audio"));
    EXPECT_EQ(sink.events[0].event, std::string("thud"));
    EXPECT_EQ(sink.events[0].value, 1.2);
}

TEST(LandingUnit, VisualDustWhereTheBodyTouches) {
    ListSink sink;
    LandingVisual visual;
    visual.observe(0.0, 0.5, sink);   // leaving the ground
    visual.observe(0.5, 0.2, sink);   // in the air
    EXPECT_TRUE(sink.events.empty());
    visual.observe(0.2, 0.0, sink);   // touching
    ASSERT_EQ(sink.events.size(), 1u);
    EXPECT_EQ(sink.events[0].event, std::string("dust"));
}

TEST(LandingUnit, ScoreCountsLandings) {
    ListSink sink;
    double   points = 0.0;
    LandingScore score;
    score.on_physics({{"landed", 1.0}}, points, sink);
    score.on_physics({{"jump", 1.0}}, points, sink);
    score.on_physics({{"landed", 1.0}}, points, sink);
    EXPECT_EQ(points, 20.0);
    ASSERT_EQ(sink.events.size(), 2u);
    EXPECT_EQ(sink.events[1].value, 20.0);
}

TEST(LandingUnit, SnapshotRestoresTheSameGame) {
    LandingGame game(build(kCorrect));
    game.reset(99);
    ListSink sink;
    InputFrame jump;
    jump.buttons = kJumpButton;
    game.step(jump, sink);
    for (int tick = 0; tick < 7; ++tick) {
        game.step(InputFrame{}, sink);
    }
    LandingGame copy(build(kCorrect));
    std::string error;
    ASSERT_TRUE(copy.restore(game.random_state(), game.snapshot(), error));
    EXPECT_EQ(copy.body().y, game.body().y);
    EXPECT_EQ(copy.body().vy, game.body().vy);
    EXPECT_EQ(copy.random_state(), game.random_state());
    EXPECT_FALSE(copy.restore(0, ergo::common::jsonm::JsonValue::make_object(), error));
    EXPECT_FALSE(error.empty());
}

// ---- the integration: replaying the recorded scenario ----

TEST(LandingSync, TheRecordingReplaysOnTheCorrectBuild) {
    const Scenario scenario = golden_scenario();
    ASSERT_FALSE(scenario.expected_events.empty());
    LandingReplayTarget target(build(kCorrect));
    const auto          result = run_replay(scenario, target);
    EXPECT_TRUE(result.ok);
    EXPECT_EQ(result.compared, scenario.expected_events.size());
    std::printf("  %s\n", replay_result_json(result).c_str());
}

TEST(LandingSync, ARerecordIsByteIdentical) {
    const std::string golden = read_file(ERGO_SCENARIO_LANDING_GOLDEN);
    ASSERT_FALSE(golden.empty());
    EXPECT_EQ(write_scenario(record_session(build(kCorrect))), golden);
}

TEST(LandingSync, LandingSync_OneTickShift_AudioVisualScore) {
    const Scenario scenario = golden_scenario();
    ASSERT_FALSE(scenario.expected_events.empty());
    // In the recording, the first landing's sound, dust and points share one tick.
    const std::uint64_t landing = first_tick_of(scenario.expected_events, "physics", "landed");
    ASSERT_TRUE(landing > scenario.first_compared_tick());
    EXPECT_EQ(first_tick_of(scenario.expected_events, "audio", "thud"), landing);
    EXPECT_EQ(first_tick_of(scenario.expected_events, "visual", "dust"), landing);
    EXPECT_EQ(first_tick_of(scenario.expected_events, "score", "points"), landing);

    LandingReplayTarget target(build(kShifted));
    const auto          result = run_replay(scenario, target);
    const std::string   json   = replay_result_json(result);
    std::printf("  %s\n", json.c_str());

    EXPECT_FALSE(result.ok);
    ASSERT_TRUE(result.first_diff.has_value());
    const EventDiff& diff = *result.first_diff;
    EXPECT_EQ(diff.tick, landing);
    EXPECT_EQ(diff.module, std::string("physics"));
    ASSERT_TRUE(diff.expected.has_value());
    ASSERT_TRUE(diff.got.has_value());
    EXPECT_EQ(diff.expected->event, std::string("landed"));
    EXPECT_EQ(diff.got->tick, landing);
    EXPECT_EQ(diff.got->module, std::string("visual"));
    EXPECT_EQ(diff.got->event, std::string("dust"));
    // The desync itself: dust on the touch tick, sound and points a tick later.
    EXPECT_EQ(first_tick_of(result.got, "visual", "dust"), landing);
    EXPECT_EQ(first_tick_of(result.got, "audio", "thud"), landing + 1);
    EXPECT_EQ(first_tick_of(result.got, "score", "points"), landing + 1);
    const std::string head = "{\"schema\":\"ergo-scenario-result-v1\",\"ok\":false,\"compared\":" +
                             std::to_string(result.compared) + ",\"first_diff\":{\"tick\":" + std::to_string(landing) +
                             ",\"module\":\"physics\",\"expected\":{\"tick\":" + std::to_string(landing) +
                             ",\"module\":\"physics\",\"event\":\"landed\"";
    EXPECT_EQ(json.rfind(head, 0), 0u);
}
