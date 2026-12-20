#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "ergo/scenario/recorder.h"
#include "ergo/scenario/replay.h"
#include "ergo/scenario/scenario_json.h"

using ergo::common::jsonm::JsonValue;
using ergo::scenario::compare_events;
using ergo::scenario::EventSink;
using ergo::scenario::GameEvent;
using ergo::scenario::InputFrame;
using ergo::scenario::IReplayTarget;
using ergo::scenario::RecorderOptions;
using ergo::scenario::replay_result_json;
using ergo::scenario::run_replay;
using ergo::scenario::Scenario;
using ergo::scenario::ScenarioRecorder;

namespace {

/// A small deterministic game: every pressed tick adds the buttons and a random 0..15 to a sum.
class SumGame {
public:
    void reset(std::uint64_t seed, double sum) {
        rng_ = seed;
        sum_ = sum;
    }
    void step(const InputFrame& input, EventSink& sink) {
        rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull;
        if (input.buttons != 0) {
            sum_ += input.buttons + static_cast<double>(rng_ >> 60);
            sink.emit("sum", "added", sum_);
        }
    }
    [[nodiscard]] std::uint64_t rng() const { return rng_; }
    [[nodiscard]] double        sum() const { return sum_; }
    [[nodiscard]] JsonValue     snapshot() const {
        JsonValue state = JsonValue::make_object();
        state.set("sum", JsonValue::make_number(sum_));
        return state;
    }

private:
    std::uint64_t rng_ = 0;
    double        sum_ = 0.0;
};

class SumTarget final : public IReplayTarget {
public:
    bool reset(std::uint64_t seed, const JsonValue& state, std::string& error) override {
        const JsonValue* sum = state.find("sum");
        if (sum == nullptr || !sum->is_number()) {
            error = "no sum";
            return false;
        }
        game.reset(seed, sum->n);
        return true;
    }
    void step(std::uint64_t /*tick*/, const InputFrame& input, EventSink& events) override {
        ++steps;
        game.step(input, events);
    }

    SumGame       game;
    std::uint64_t steps = 0;
};

class RecorderSink final : public EventSink {
public:
    explicit RecorderSink(ScenarioRecorder& recorder) : recorder_(recorder) {}
    std::uint64_t tick = 0;
    void emit(const std::string& module, const std::string& event, double value) override {
        recorder_.record_event(GameEvent{tick, module, event, value});
    }

private:
    ScenarioRecorder& recorder_;
};

InputFrame pressed_on_odd_tens(std::uint64_t tick) {
    InputFrame input;
    input.tick    = tick;
    input.buttons = (tick % 20 == 10) ? 3u : 0u;
    return input;
}

/// Play `ticks` ticks of SumGame from seed 77, recording as a host does.
ScenarioRecorder play_and_record(std::uint64_t ticks, RecorderOptions options) {
    ScenarioRecorder recorder(options);
    RecorderSink     sink(recorder);
    SumGame          game;
    game.reset(77, 0.0);
    for (std::uint64_t tick = 1; tick <= ticks; ++tick) {
        const InputFrame input = pressed_on_odd_tens(tick);
        recorder.record_tick(tick, input);
        sink.tick = tick;
        game.step(input, sink);
        if (recorder.wants_keyframe(tick)) {
            recorder.record_keyframe(tick, game.rng(), game.snapshot());
        }
    }
    return recorder;
}

const std::vector<GameEvent> kExpected{
    {10, "physics", "landed", 1.0}, {10, "audio", "thud", 1.0}, {12, "score", "points", 10.0}};

} // namespace

TEST(ScenarioCompare, EqualStreamsMatch) {
    const auto result = compare_events(kExpected, kExpected);
    EXPECT_TRUE(result.ok);
    EXPECT_EQ(result.compared, 3u);
    EXPECT_FALSE(result.first_diff.has_value());
    EXPECT_EQ(replay_result_json(result),
              std::string("{\"schema\":\"ergo-scenario-result-v1\",\"ok\":true,\"compared\":3,\"first_diff\":null}"));
}

TEST(ScenarioCompare, ValuesWithin1eMinus9AreEqual) {
    auto got = kExpected;
    got[2].value += 5e-10;
    EXPECT_TRUE(compare_events(kExpected, got).ok);
    got[2].value += 1e-8;
    EXPECT_FALSE(compare_events(kExpected, got).ok);
}

TEST(ScenarioCompare, AMissingEventIsReportedWithNoGot) {
    const std::vector<GameEvent> got(kExpected.begin(), kExpected.begin() + 2);
    const auto result = compare_events(kExpected, got);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.compared, 2u);
    ASSERT_TRUE(result.first_diff.has_value());
    EXPECT_EQ(result.first_diff->tick, 12u);
    EXPECT_EQ(result.first_diff->module, std::string("score"));
    EXPECT_TRUE(result.first_diff->expected.has_value());
    EXPECT_FALSE(result.first_diff->got.has_value());
    EXPECT_NE(replay_result_json(result).find("\"got\":null"), std::string::npos);
}

TEST(ScenarioCompare, AnExtraEventIsReportedWithNoExpected) {
    auto got = kExpected;
    got.push_back(GameEvent{15, "visual", "dust", 0.0});
    const auto result = compare_events(kExpected, got);
    EXPECT_FALSE(result.ok);
    ASSERT_TRUE(result.first_diff.has_value());
    EXPECT_EQ(result.first_diff->tick, 15u);
    EXPECT_EQ(result.first_diff->module, std::string("visual"));
    EXPECT_FALSE(result.first_diff->expected.has_value());
    EXPECT_NE(replay_result_json(result).find("\"expected\":null"), std::string::npos);
}

TEST(ScenarioCompare, TheDiffIsAnchoredOnTheEarlierTick) {
    auto got = kExpected;
    got[1] = GameEvent{9, "visual", "dust", 0.0};  // something happened a tick early
    const auto result = compare_events(kExpected, got);
    ASSERT_TRUE(result.first_diff.has_value());
    EXPECT_EQ(result.compared, 1u);
    EXPECT_EQ(result.first_diff->tick, 9u);
    EXPECT_EQ(result.first_diff->module, std::string("visual"));
    EXPECT_EQ(replay_result_json(result),
              std::string("{\"schema\":\"ergo-scenario-result-v1\",\"ok\":false,\"compared\":1,\"first_diff\":"
                          "{\"tick\":9,\"module\":\"visual\","
                          "\"expected\":{\"tick\":10,\"module\":\"audio\",\"event\":\"thud\",\"value\":1},"
                          "\"got\":{\"tick\":9,\"module\":\"visual\",\"event\":\"dust\",\"value\":0}}}"));
}

TEST(ScenarioRecorder, NoKeyframeMeansNoScenario) {
    ScenarioRecorder recorder;
    std::string      error;
    EXPECT_FALSE(recorder.capture(0, error).has_value());
    recorder.record_tick(1, InputFrame{});
    EXPECT_FALSE(recorder.capture(0, error).has_value());
    EXPECT_FALSE(error.empty());
}

TEST(ScenarioRecorder, ThePreRollMustLeaveATickToCompare) {
    RecorderOptions options;
    options.keyframe_interval = 10;
    auto        recorder = play_and_record(25, options);
    std::string error;
    EXPECT_TRUE(recorder.capture(14, error).has_value());   // keyframe 10, ticks 25 compared
    EXPECT_FALSE(recorder.capture(15, error).has_value());  // keyframe 10 + 15 = 25: nothing left
}

TEST(ScenarioRecorder, CaptureStartsAtTheOldestKeyframeTheRingCovers) {
    RecorderOptions options;
    options.input_capacity    = 100;
    options.keyframe_interval = 30;
    auto        recorder = play_and_record(250, options);  // ring: 151..250; keyframes 150 (151 - 1) qualifies
    std::string error;
    const auto  scenario = recorder.capture(5, error);
    ASSERT_TRUE(scenario.has_value());
    EXPECT_EQ(scenario->start_tick, 150u);
    EXPECT_EQ(scenario->end_tick, 250u);
    // Only pressed ticks are written (the others are "no input").
    ASSERT_EQ(scenario->inputs.size(), 5u);
    EXPECT_EQ(scenario->inputs[0].tick, 170u);
    // Events of the pre-roll (151..155) and before are not expected; 170, 190, ..., 250 are.
    ASSERT_EQ(scenario->expected_events.size(), 5u);
    EXPECT_EQ(scenario->expected_events[0].tick, 170u);
}

TEST(ScenarioReplay, ARecordedSessionReplaysExactly) {
    RecorderOptions options;
    options.input_capacity    = 120;
    options.keyframe_interval = 25;
    auto        recorder = play_and_record(300, options);
    std::string error;
    const auto  captured = recorder.capture(10, error);
    ASSERT_TRUE(captured.has_value());

    Scenario scenario;
    ASSERT_TRUE(ergo::scenario::read_scenario(ergo::scenario::write_scenario(*captured), scenario, error));
    SumTarget  target;
    const auto result = run_replay(scenario, target);
    EXPECT_TRUE(result.ok);
    EXPECT_GT(result.compared, 0u);
    EXPECT_EQ(result.compared, scenario.expected_events.size());
    EXPECT_EQ(target.steps, scenario.end_tick - scenario.start_tick);
}

TEST(ScenarioReplay, ADifferentSeedIsCaught) {
    RecorderOptions options;
    options.keyframe_interval = 20;
    auto        recorder = play_and_record(120, options);
    std::string error;
    auto        scenario = recorder.capture(0, error);
    ASSERT_TRUE(scenario.has_value());
    scenario->seed ^= 0xFFull << 56;  // the random part of every sum changes
    SumTarget  target;
    const auto result = run_replay(*scenario, target);
    EXPECT_FALSE(result.ok);
    ASSERT_TRUE(result.first_diff.has_value());
    EXPECT_EQ(result.first_diff->module, std::string("sum"));
}

TEST(ScenarioReplay, AStateTheTargetCannotReadIsAnError) {
    Scenario scenario;
    scenario.start_tick    = 0;
    scenario.end_tick      = 5;
    scenario.initial_state = JsonValue::make_object();
    SumTarget  target;
    const auto result = run_replay(scenario, target);
    EXPECT_FALSE(result.ok);
    EXPECT_EQ(result.error, std::string("reset failed: no sum"));
    EXPECT_EQ(target.steps, 0u);
    EXPECT_NE(replay_result_json(result).find("\"error\":\"reset failed: no sum\""), std::string::npos);
}
