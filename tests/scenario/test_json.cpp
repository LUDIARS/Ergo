#include <gtest/gtest.h>

#include <string>

#include "ergo/scenario/scenario_json.h"

using ergo::common::jsonm::JsonValue;
using ergo::scenario::GameEvent;
using ergo::scenario::InputFrame;
using ergo::scenario::Scenario;
using ergo::scenario::read_scenario;
using ergo::scenario::write_scenario;

namespace {

Scenario sample() {
    Scenario scenario;
    scenario.seed           = 12345;
    scenario.start_tick     = 600;
    scenario.end_tick       = 700;
    scenario.pre_roll_ticks = 30;
    scenario.initial_state  = JsonValue::make_object();
    scenario.initial_state.set("y", JsonValue::make_number(4.0));
    scenario.initial_state.set("vy", JsonValue::make_number(-0.1));
    scenario.initial_state.set("name", JsonValue::make_string("a \"quoted\" body"));
    InputFrame jump;
    jump.tick    = 601;
    jump.buttons = 1;
    jump.axes    = {0.0f, -0.25f, 0.1f, 1.0f};
    scenario.inputs.push_back(jump);
    scenario.expected_events.push_back(GameEvent{640, "physics", "landed", 1.15});
    scenario.expected_events.push_back(GameEvent{640, "audio", "thud", 1.15});
    return scenario;
}

/// read_scenario() on `text` fails, and the error names `where`.
bool refused_at(const std::string& text, const std::string& where) {
    Scenario    out;
    std::string error;
    return !read_scenario(text, out, error) && error.find(where) != std::string::npos;
}

std::string replaced(std::string text, const std::string& from, const std::string& to) {
    const auto at = text.find(from);
    return at == std::string::npos ? text : text.replace(at, from.size(), to);
}

} // namespace

TEST(ScenarioJson, WriteThenReadGivesTheSameScenario) {
    const Scenario original = sample();
    Scenario       back;
    std::string    error;
    ASSERT_TRUE(read_scenario(write_scenario(original), back, error));
    EXPECT_EQ(back.seed, original.seed);
    EXPECT_EQ(back.start_tick, 600u);
    EXPECT_EQ(back.end_tick, 700u);
    EXPECT_EQ(back.pre_roll_ticks, 30u);
    ASSERT_EQ(back.inputs.size(), 1u);
    EXPECT_EQ(back.inputs[0].tick, 601u);
    EXPECT_EQ(back.inputs[0].buttons, 1u);
    EXPECT_EQ(back.inputs[0].axes[1], -0.25f);
    EXPECT_EQ(back.inputs[0].axes[2], 0.1f);  // floats survive exactly
    ASSERT_EQ(back.expected_events.size(), 2u);
    EXPECT_EQ(back.expected_events[1].module, std::string("audio"));
    EXPECT_EQ(back.expected_events[1].value, 1.15);  // doubles survive exactly
    EXPECT_EQ(back.initial_state.find("vy")->n, -0.1);
    EXPECT_EQ(back.initial_state.find("name")->s, std::string("a \"quoted\" body"));
    EXPECT_EQ(write_scenario(back), write_scenario(original));
}

TEST(ScenarioJson, TheTextHasAFixedLayout) {
    const std::string text = write_scenario(sample());
    EXPECT_EQ(text.rfind("{\n  \"schema\": \"ergo-scenario-v1\",\n  \"seed\": 12345,\n", 0), 0u);
    EXPECT_NE(text.find("\"initial_state\": {\"name\": \"a \\\"quoted\\\" body\", \"vy\": -0.1, \"y\": 4},"),
              std::string::npos);
    EXPECT_NE(text.find("    {\"tick\": 601, \"buttons\": 1, \"axes\": [0, -0.25, 0.1, 1]}\n"), std::string::npos);
    EXPECT_NE(text.find("{\"tick\": 640, \"module\": \"physics\", \"event\": \"landed\", \"value\": 1.15}"),
              std::string::npos);
    EXPECT_EQ(text.back(), '\n');
}

TEST(ScenarioJson, NumbersAreTheShortestThatReadBack) {
    Scenario scenario = sample();
    scenario.expected_events = {GameEvent{650, "score", "points", 10.0},   GameEvent{650, "score", "points", 1200.0},
                                GameEvent{650, "score", "points", 0.001},  GameEvent{650, "score", "points", -2.5},
                                GameEvent{650, "score", "points", 1e20},   GameEvent{650, "score", "points", 0.1 + 0.2}};
    const std::string text = write_scenario(scenario);
    EXPECT_NE(text.find("\"value\": 10}"), std::string::npos);
    EXPECT_NE(text.find("\"value\": 1200}"), std::string::npos);
    EXPECT_NE(text.find("\"value\": 0.001}"), std::string::npos);
    EXPECT_NE(text.find("\"value\": -2.5}"), std::string::npos);
    EXPECT_NE(text.find("\"value\": 1e+20}"), std::string::npos);
    EXPECT_NE(text.find("\"value\": 0.30000000000000004}"), std::string::npos);
    Scenario    back;
    std::string error;
    ASSERT_TRUE(read_scenario(text, back, error));
    ASSERT_EQ(back.expected_events.size(), 6u);
    EXPECT_EQ(back.expected_events[5].value, 0.1 + 0.2);
}

TEST(ScenarioJson, EmptyListsAreWrittenOnOneLine) {
    Scenario scenario = sample();
    scenario.inputs.clear();
    scenario.expected_events.clear();
    const std::string text = write_scenario(scenario);
    EXPECT_NE(text.find("\"inputs\": [],"), std::string::npos);
    EXPECT_NE(text.find("\"events\": []"), std::string::npos);
    Scenario    back;
    std::string error;
    EXPECT_TRUE(read_scenario(text, back, error));
}

TEST(ScenarioJson, ASeedAbove2To53IsAStringAndSurvives) {
    Scenario scenario = sample();
    scenario.seed     = 0xFFFFFFFFFFFFFFFFull;
    const std::string text = write_scenario(scenario);
    EXPECT_NE(text.find("\"seed\": \"18446744073709551615\""), std::string::npos);
    Scenario    back;
    std::string error;
    ASSERT_TRUE(read_scenario(text, back, error));
    EXPECT_EQ(back.seed, 0xFFFFFFFFFFFFFFFFull);
}

TEST(ScenarioJson, RefusesTextThatIsNotAnObject) {
    EXPECT_TRUE(refused_at("not json", "scenario"));
    EXPECT_TRUE(refused_at("[1, 2]", "scenario"));
}

TEST(ScenarioJson, RefusesAnotherSchema) {
    EXPECT_TRUE(refused_at(replaced(write_scenario(sample()), "ergo-scenario-v1", "ergo-scenario-v2"), "schema"));
}

TEST(ScenarioJson, RefusesAMissingKey) {
    EXPECT_TRUE(refused_at(replaced(write_scenario(sample()), "\"end_tick\"", "\"end_tock\""), "end_tick"));
    EXPECT_TRUE(refused_at(replaced(write_scenario(sample()), "\"initial_state\"", "\"state\""), "initial_state"));
    EXPECT_TRUE(refused_at(replaced(write_scenario(sample()), "\"events\"", "\"evts\""), "expected.events"));
}

TEST(ScenarioJson, RefusesAMistypedValue) {
    const std::string text = write_scenario(sample());
    EXPECT_TRUE(refused_at(replaced(text, "\"start_tick\": 600", "\"start_tick\": \"600\""), "start_tick"));
    EXPECT_TRUE(refused_at(replaced(text, "\"start_tick\": 600", "\"start_tick\": 600.5"), "start_tick"));
    EXPECT_TRUE(refused_at(replaced(text, "\"buttons\": 1", "\"buttons\": -1"), "inputs[0].buttons"));
    EXPECT_TRUE(refused_at(replaced(text, "[0, -0.25, 0.1, 1]", "[0, 0]"), "inputs[0].axes"));
    EXPECT_TRUE(refused_at(replaced(text, "\"module\": \"physics\"", "\"module\": \"\""), "expected.events[0].module"));
    EXPECT_TRUE(refused_at(replaced(text, "\"seed\": 12345", "\"seed\": \"12x\""), "seed"));
    EXPECT_TRUE(refused_at(replaced(text, "\"seed\": 12345", "\"seed\": \"99999999999999999999\""), "seed"));
}

TEST(ScenarioJson, RefusesTicksOutOfRangeOrOrder) {
    const std::string text = write_scenario(sample());
    EXPECT_TRUE(refused_at(replaced(text, "\"tick\": 601", "\"tick\": 600"), "inputs[0].tick"));
    EXPECT_TRUE(refused_at(replaced(text, "\"tick\": 601", "\"tick\": 701"), "inputs[0].tick"));
    // An event inside the pre-roll (600 + 30) is not one the recorder writes.
    EXPECT_TRUE(refused_at(replaced(text, "\"tick\": 640, \"module\": \"physics\"", "\"tick\": 630, \"module\": \"physics\""),
                           "expected.events[0].tick"));
    // Events must not go back in time.
    EXPECT_TRUE(refused_at(replaced(text, "\"tick\": 640, \"module\": \"audio\"", "\"tick\": 639, \"module\": \"audio\""),
                           "expected.events[1].tick"));
    // A pre-roll that leaves nothing to compare.
    EXPECT_TRUE(refused_at(replaced(text, "\"pre_roll_ticks\": 30", "\"pre_roll_ticks\": 100"), "end_tick"));
}
