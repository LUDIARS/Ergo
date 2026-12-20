#include "ergo/scenario/replay.h"

#include <cmath>
#include <utility>

namespace ergo::scenario {
namespace {

constexpr double kValueTolerance = 1e-9;

/// The only outlet the game under test has during a replay: events are kept, nothing else happens.
class CollectingSink final : public EventSink {
public:
    CollectingSink(std::uint64_t first_kept_tick, std::vector<GameEvent>& events)
        : first_kept_tick_(first_kept_tick), events_(events) {}

    void set_tick(std::uint64_t tick) noexcept { tick_ = tick; }

    void emit(const std::string& module, const std::string& event, double value) override {
        if (tick_ >= first_kept_tick_) {
            events_.push_back(GameEvent{tick_, module, event, value});
        }
    }

private:
    std::uint64_t           first_kept_tick_;
    std::uint64_t           tick_ = 0;
    std::vector<GameEvent>& events_;
};

/// The diff between the two events at one position (either may be missing, not both).
EventDiff make_diff(std::optional<GameEvent> expected, std::optional<GameEvent> got) {
    EventDiff  diff;
    const bool got_first = got && (!expected || got->tick < expected->tick);
    const std::optional<GameEvent>& anchor = got_first ? got : expected;
    if (anchor) {
        diff.tick   = anchor->tick;
        diff.module = anchor->module;
    }
    diff.expected = std::move(expected);
    diff.got      = std::move(got);
    return diff;
}

std::optional<GameEvent> event_at(const std::vector<GameEvent>& events, std::size_t index) {
    return index < events.size() ? std::optional<GameEvent>(events[index]) : std::nullopt;
}

} // namespace

bool same_event(const GameEvent& lhs, const GameEvent& rhs) noexcept {
    return lhs.tick == rhs.tick && lhs.module == rhs.module && lhs.event == rhs.event &&
           std::fabs(lhs.value - rhs.value) <= kValueTolerance;
}

ReplayResult compare_events(const std::vector<GameEvent>& expected, const std::vector<GameEvent>& got) {
    ReplayResult result;
    result.got = got;
    std::size_t index = 0;
    while (index < expected.size() && index < got.size()) {
        if (!same_event(expected[index], got[index])) {
            result.first_diff = make_diff(expected[index], got[index]);
            return result;
        }
        ++index;
        result.compared = index;
    }
    if (index < expected.size() || index < got.size()) {
        result.first_diff = make_diff(event_at(expected, index), event_at(got, index));
        return result;
    }
    result.ok = true;
    return result;
}

ReplayResult run_replay(const Scenario& scenario, IReplayTarget& target) {
    std::string error;
    if (!target.reset(scenario.seed, scenario.initial_state, error)) {
        ReplayResult failed;
        failed.error = "reset failed: " + error;
        return failed;
    }
    std::vector<GameEvent> got;
    CollectingSink         sink(scenario.first_compared_tick(), got);
    auto                   next_input = scenario.inputs.begin();
    for (std::uint64_t tick = scenario.start_tick + 1; tick <= scenario.end_tick; ++tick) {
        InputFrame input;
        input.tick = tick;
        if (next_input != scenario.inputs.end() && next_input->tick == tick) {
            input = *next_input;
            ++next_input;
        }
        sink.set_tick(tick);
        target.step(tick, input, sink);
    }
    return compare_events(scenario.expected_events, got);
}

} // namespace ergo::scenario
