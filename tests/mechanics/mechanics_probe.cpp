// mechanics_probe — links the ERGO_MODULE_SET=mechanics libraries and runs 600 fixed ticks headless.
// No window, GPU or audio device is touched; the process start-to-exit time is the mechanics cold start
// (spec/setup/module-sets.md). The first output line is checked by the mechanics_probe ctest.
#include <chrono>
#include <cstdio>

#include "ergo/frame/counter.h"
#include "ergo/health/health.h"
#include "ergo/physics2d/world.h"
#include "ergo/world_time/world_time.h"

int main() {
    constexpr int   kTicks = 600;
    constexpr float kDt    = 1.0f / 60.0f;
    const auto started = std::chrono::steady_clock::now();

    ergo::physics2d::World world;
    ergo::physics2d::BodyDef def;
    def.position = {{0.0f, 10.0f}};
    const auto body = world.create_body(def, ergo::physics2d::Shape{});
    ergo::health::Health health(ergo::health::Config{});
    auto& time    = ergo::world_time::Engine::instance();
    auto& counter = ergo::frame::Counter::instance();

    for (int tick = 0; tick < kTicks; ++tick) {
        world.step(time.update(kDt));
        counter.tick();
        if (tick == kTicks / 2) health.apply_damage(10);
    }

    const auto* b = world.get_body(body);
    const auto  us = std::chrono::duration_cast<std::chrono::microseconds>(
                        std::chrono::steady_clock::now() - started).count();
    std::printf("mechanics_probe ticks=%d y=%.3f hp=%d sim_us=%lld\n", kTicks,
                b ? static_cast<double>(b->position[1]) : -1.0, static_cast<int>(health.hp()),
                static_cast<long long>(us));
    return (b && health.hp() == 90) ? 0 : 1;
}
