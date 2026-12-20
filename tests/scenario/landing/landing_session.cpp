#include "landing_session.h"

#include <algorithm>
#include <array>
#include <string>

#include "ergo/scenario/recorder.h"
#include "landing_game.h"

namespace ergo::scenario::landing {
namespace {

constexpr std::array<std::uint64_t, 5> kJumpTicks{30, 160, 230, 300, 345};
constexpr std::uint64_t                kStickFirst = 200;
constexpr std::uint64_t                kStickLast  = 205;
constexpr float                        kStickLeft  = -0.25f;

/// In play the host would also route events to the speaker, particles and save data; recording only keeps them.
class RecordingSink final : public EventSink {
public:
    explicit RecordingSink(ScenarioRecorder& recorder) : recorder_(recorder) {}
    void set_tick(std::uint64_t tick) noexcept { tick_ = tick; }
    void emit(const std::string& module, const std::string& event, double value) override {
        recorder_.record_event(GameEvent{tick_, module, event, value});
    }

private:
    ScenarioRecorder& recorder_;
    std::uint64_t     tick_ = 0;
};

} // namespace

InputFrame scripted_input(std::uint64_t tick) {
    InputFrame input;
    input.tick = tick;
    if (std::find(kJumpTicks.begin(), kJumpTicks.end(), tick) != kJumpTicks.end()) {
        input.buttons = kJumpButton;
    }
    if (tick >= kStickFirst && tick <= kStickLast) {
        input.axes[0] = kStickLeft;
    }
    return input;
}

Scenario record_session(const PhysicsConfig& config, const SessionPlan& plan) {
    LandingGame game(config);
    game.reset(plan.seed);
    RecorderOptions options;
    options.input_capacity    = static_cast<std::size_t>(plan.input_capacity);
    options.keyframe_interval = plan.keyframe_interval;
    ScenarioRecorder recorder(options);
    RecordingSink    sink(recorder);

    for (std::uint64_t tick = 1; tick <= plan.ticks; ++tick) {
        const InputFrame input = scripted_input(tick);
        recorder.record_tick(tick, input);
        sink.set_tick(tick);
        game.step(input, sink);
        if (recorder.wants_keyframe(tick)) {
            recorder.record_keyframe(tick, game.random_state(), game.snapshot());
        }
    }
    std::string error;
    auto        scenario = recorder.capture(plan.pre_roll_ticks, error);
    return scenario ? *scenario : Scenario{};
}

} // namespace ergo::scenario::landing
