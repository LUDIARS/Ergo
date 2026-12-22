#include "ergo/live_review/providers.h"

#include "ergo/world_time/world_time.h"

namespace ergo::live_review {

namespace {

class WorldTimePause final : public IPauseSource {
public:
    std::uint32_t acquire(std::string_view reason) override {
        return world_time::Engine::instance().acquire_pause(reason);
    }
    void release(std::uint32_t token) override { world_time::Engine::instance().release_pause(token); }
    bool is_paused() const override { return world_time::Engine::instance().is_paused(); }
    std::size_t pause_count() const override { return world_time::Engine::instance().pause_count(); }
    double world_time_seconds() const override { return world_time::Engine::instance().world_time_seconds(); }
};

} // namespace

IPauseSource& world_time_pause() {
    static WorldTimePause source;
    return source;
}

} // namespace ergo::live_review
