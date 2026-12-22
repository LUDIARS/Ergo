/// Dummy plug — no-op implementation of every ergo_world_time symbol.
/// Used by hosts that want to disable the feature at link time without
/// changing call sites. Effects are ignored and pausing is not supported:
/// `acquire_pause` returns 0 ("this app cannot pause") and `advance` always
/// passes real time through (`world_dt = real_dt`).

#include "ergo/world_time/world_time.h"

namespace ergo::world_time {

struct Engine::Impl {
    double world_seconds = 0.0;   // keeps world_time_seconds() == sum of world_dt
};

Engine& Engine::instance() {
    static Engine e;
    return e;
}

Engine::Engine()  : impl_(std::make_unique<Impl>()) {}
Engine::~Engine() = default;

void Engine::hit_stop(float)                              {}
void Engine::hit_slow(float, float, float, float, Ease)   {}
void Engine::force_stop()                                 {}

PauseToken  Engine::acquire_pause(std::string_view) { return 0; }
void        Engine::release_pause(PauseToken)       {}
bool        Engine::is_paused()   const             { return false; }
std::size_t Engine::pause_count() const             { return 0; }

FrameTimes Engine::advance(float real_dt) {
    const float dt = real_dt < 0.0f ? 0.0f : real_dt;
    impl_->world_seconds += static_cast<double>(dt);
    return FrameTimes{dt, dt, 1.0f, false};
}

float Engine::update(float real_dt) { return advance(real_dt).world_dt; }

void Engine::register_target(ITimeScaleTarget*)   {}
void Engine::unregister_target(ITimeScaleTarget*) {}

Phase       Engine::current_phase()      const { return Phase::None; }
float       Engine::current_time_scale() const { return 1.0f; }
float       Engine::effect_time_scale()  const { return 1.0f; }
double      Engine::world_time_seconds() const { return impl_->world_seconds; }
bool        Engine::is_hit_stop()        const { return false; }
bool        Engine::is_hit_slow()        const { return false; }
std::size_t Engine::target_count()       const { return 0; }

} // namespace ergo::world_time
