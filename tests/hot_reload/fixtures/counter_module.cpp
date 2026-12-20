// A hot module for test_hot_reload_host, built once per variant (ERGO_HOT_FIXTURE_<VARIANT>):
//   V1 / V2    well-formed; the tick adds 1 / 10 to value
//   BAD_SIZE   declares a larger state      -> state_size_mismatch
//   BAD_ALIGN  declares another alignment   -> state_align_mismatch
//   BAD_ABI    declares another ABI version -> abi_version_mismatch
//   NO_ENTRY   exports no entry point       -> no_entry_point
// Keeps no state of its own: everything lives in the host's CounterState.
#include <stddef.h>

#include "counter_state.h"
#include "ergo/hot_reload/ergo_hot_api.h"

namespace {

#if defined(ERGO_HOT_FIXTURE_V2)
constexpr int64_t kStep = 10;
#else
constexpr int64_t kStep = 1;
#endif

#if defined(ERGO_HOT_FIXTURE_BAD_SIZE)
constexpr uint32_t kStateSize = sizeof(CounterState) + 8;
#else
constexpr uint32_t kStateSize = sizeof(CounterState);
#endif

#if defined(ERGO_HOT_FIXTURE_BAD_ALIGN)
constexpr uint32_t kStateAlign = alignof(CounterState) * 2;
#else
constexpr uint32_t kStateAlign = alignof(CounterState);
#endif

#if defined(ERGO_HOT_FIXTURE_BAD_ABI)
constexpr uint32_t kAbi = ERGO_HOT_ABI_VERSION + 1;
#else
constexpr uint32_t kAbi = ERGO_HOT_ABI_VERSION;
#endif

void init_state(void* state, const ErgoHostApi* host) {
    auto* counter = static_cast<CounterState*>(state);
    counter->ticks      = 0;
    counter->value      = 0;
    counter->init_calls += 1;
    counter->reloads    = 0;
    counter->gain       = 1.0;
    counter->last_tick  = 0;
    host->log(host->ctx, ERGO_HOT_LOG_INFO, "counter: init");
}

void tick(void* state, uint64_t tick_number, float /*dt*/, const ErgoHostApi* host) {
    auto* counter = static_cast<CounterState*>(state);
    counter->ticks += 1;
    counter->value += kStep;
    counter->gain      = host->config_number(host->ctx, "gain", 1.0);
    counter->last_tick = tick_number;
    host->emit(host->ctx, "score", "count", static_cast<double>(counter->value));
}

void on_reloaded(void* state, const ErgoHostApi* /*host*/) {
    static_cast<CounterState*>(state)->reloads += 1;
}

constexpr ErgoGameModule kModule = {
    kAbi, kStateSize, kStateAlign, 0u,
#if defined(ERGO_HOT_FIXTURE_V2)
    "counter_v2",
#else
    "counter_v1",
#endif
    &init_state, &tick, &on_reloaded,
};

} // namespace

#if !defined(ERGO_HOT_FIXTURE_NO_ENTRY)
extern "C" ERGO_HOT_EXPORT const ErgoGameModule* ergo_hot_get_module_v1(void) { return &kModule; }
#else
// Something to export, so the library is otherwise ordinary.
extern "C" ERGO_HOT_EXPORT int ergo_hot_fixture_not_an_entry(void) { return kModule.state_size != 0u; }
#endif
