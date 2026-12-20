#pragma once
// The game state shared by the counter fixture modules and test_hot_reload_host (plain data, host-owned).
#include <stdint.h>

struct CounterState {
    uint64_t ticks;        // ticks run on this state
    int64_t  value;        // += step every tick (v1: 1, v2: 10)
    uint32_t init_calls;   // init_state calls (1 for the life of the state)
    uint32_t reloads;      // on_reloaded calls
    double   gain;         // config_number("gain", 1.0) seen by the last tick
    uint64_t last_tick;    // the tick number passed to the last tick()
};
