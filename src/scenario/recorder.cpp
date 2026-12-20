#include "ergo/scenario/recorder.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace ergo::scenario {

ScenarioRecorder::ScenarioRecorder(RecorderOptions options)
    : options_(options), inputs_(options.input_capacity) {
    options_.keyframe_interval = std::max<std::uint64_t>(options_.keyframe_interval, 1);
}

void ScenarioRecorder::record_tick(std::uint64_t tick, const InputFrame& input) {
    InputFrame frame = input;
    frame.tick       = tick;
    inputs_.push(frame);
    trim();
}

void ScenarioRecorder::record_event(const GameEvent& event) {
    events_.push_back(event);
}

bool ScenarioRecorder::wants_keyframe(std::uint64_t tick) const noexcept {
    return tick % options_.keyframe_interval == 0;
}

void ScenarioRecorder::record_keyframe(std::uint64_t tick, std::uint64_t seed, common::jsonm::JsonValue state) {
    keyframes_.push_back(Keyframe{tick, seed, std::move(state)});
    trim();
}

void ScenarioRecorder::trim() {
    if (inputs_.empty()) {
        return;
    }
    // A replay from a keyframe needs the input of every tick after it.
    const std::uint64_t oldest_input = inputs_.oldest_tick();
    while (!keyframes_.empty() && keyframes_.front().tick + 1 < oldest_input) {
        keyframes_.pop_front();
    }
    while (!events_.empty() && events_.front().tick < oldest_input) {
        events_.pop_front();
    }
}

std::optional<Scenario> ScenarioRecorder::capture(std::uint32_t pre_roll_ticks, std::string& error) const {
    if (inputs_.empty()) {
        error = "no tick has been recorded yet";
        return std::nullopt;
    }
    const std::uint64_t end_tick = inputs_.newest_tick();
    const auto usable = std::find_if(keyframes_.begin(), keyframes_.end(), [&](const Keyframe& keyframe) {
        return keyframe.tick + 1 >= inputs_.oldest_tick() && keyframe.tick < end_tick;
    });
    if (usable == keyframes_.end()) {
        error = "no keyframe within the recorded inputs yet";
        return std::nullopt;
    }
    if (usable->tick + pre_roll_ticks >= end_tick) {
        error = "the pre-roll covers every recorded tick; nothing would be compared";
        return std::nullopt;
    }

    Scenario scenario;
    scenario.seed           = usable->seed;
    scenario.start_tick     = usable->tick;
    scenario.end_tick       = end_tick;
    scenario.pre_roll_ticks = pre_roll_ticks;
    scenario.initial_state  = usable->state;
    for (const InputFrame& frame : inputs_.range(scenario.start_tick + 1, end_tick)) {
        if (!frame.empty()) {
            scenario.inputs.push_back(frame);
        }
    }
    for (const GameEvent& event : events_) {
        if (event.tick >= scenario.first_compared_tick() && event.tick <= end_tick) {
            scenario.expected_events.push_back(event);
        }
    }
    std::stable_sort(scenario.expected_events.begin(), scenario.expected_events.end(),
                     [](const GameEvent& lhs, const GameEvent& rhs) { return lhs.tick < rhs.tick; });
    return scenario;
}

} // namespace ergo::scenario
