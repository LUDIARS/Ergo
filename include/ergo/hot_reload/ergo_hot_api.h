/* ergo_hot_api.h — the C ABI between a host and a hot-reloadable game logic module (spec/module/hot_reload.md).
 *
 * Plain C on purpose: the module side needs no C++ runtime agreement with the host, and this header is the
 * only Ergo header a module has to include. The rules the host relies on:
 *
 *   - The host owns the game state. It allocates state_size bytes aligned to state_align and passes them to
 *     every call. A module keeps no state of its own: no static or global variables, no pointers into its
 *     own code or data stored in the state (they dangle after a reload).
 *   - Every engine service reaches the module through ErgoHostApi (function pointers + an opaque context).
 *     A module does not link Ergo's static libraries (ergo_add_hot_module() checks it): those keep process
 *     state (singletons) that would exist twice.
 *   - A new module is applied at a tick boundary, never during a tick. The state continues as it is.
 *   - ERGO_HOT_ABI_VERSION covers the layout of the two structs below. state_size / state_align cover the
 *     game's own state layout. A module that disagrees with the host on any of the three is refused and the
 *     old module keeps running (a full rebuild of the host is the way forward then).
 */
#ifndef ERGO_HOT_RELOAD_ERGO_HOT_API_H
#define ERGO_HOT_RELOAD_ERGO_HOT_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ERGO_HOT_ABI_VERSION 1u

/* The symbol every module exports: const ErgoGameModule* ergo_hot_get_module_v1(void). */
#define ERGO_HOT_ENTRY_SYMBOL "ergo_hot_get_module_v1"

#if defined(_WIN32)
#define ERGO_HOT_EXPORT __declspec(dllexport)
#else
#define ERGO_HOT_EXPORT __attribute__((visibility("default")))
#endif

/* Log levels for ErgoHostApi.log. */
enum { ERGO_HOT_LOG_DEBUG = 0, ERGO_HOT_LOG_INFO = 1, ERGO_HOT_LOG_WARN = 2, ERGO_HOT_LOG_ERROR = 3 };

/* Engine services the host lends to the module. Every function receives ctx back. Valid for one call only:
 * a module must not keep the pointer (or ctx) past the call that received it. */
typedef struct ErgoHostApi {
    uint32_t abi_version;  /* ERGO_HOT_ABI_VERSION */
    uint32_t struct_size;  /* sizeof(ErgoHostApi) as the host compiled it */
    void*    ctx;

    void     (*log)(void* ctx, int level, const char* text);
    /* Input of the current tick, as recorded by the host (a replay feeds the same values). */
    uint32_t (*buttons)(void* ctx);
    float    (*axis)(void* ctx, uint32_t index);
    /* The host's seeded random stream (a module keeps no generator of its own). */
    uint32_t (*random_u32)(void* ctx);
    /* A tuning value from the host's live configuration; fallback when the key is missing. */
    double   (*config_number)(void* ctx, const char* key, double fallback);
    /* A game event (module = "physics" / "audio" / "visual" / "score" / ...). The host routes it to its
     * sinks and records it with the current tick; a replay check compares the recorded streams. */
    void     (*emit)(void* ctx, const char* module, const char* event, double value);
} ErgoHostApi;

/* What a module provides. Returned by ergo_hot_get_module_v1(); points at static constant data. */
typedef struct ErgoGameModule {
    uint32_t abi_version;  /* ERGO_HOT_ABI_VERSION */
    uint32_t state_size;   /* sizeof the game state the module was compiled against */
    uint32_t state_align;  /* alignof the same */
    uint32_t reserved;     /* 0 */
    const char* name;      /* for logs, e.g. "landing_game" */

    /* Fill a fresh state (first load only; a reload keeps the current state). Required. */
    void (*init_state)(void* state, const ErgoHostApi* host);
    /* Advance one tick. Required. */
    void (*tick)(void* state, uint64_t tick, float dt, const ErgoHostApi* host);
    /* Called once after this module replaced another one, before its first tick. Optional (may be null). */
    void (*on_reloaded)(void* state, const ErgoHostApi* host);
} ErgoGameModule;

typedef const ErgoGameModule* (*ergo_hot_get_module_fn)(void);

#ifdef __cplusplus
}
#endif

#endif /* ERGO_HOT_RELOAD_ERGO_HOT_API_H */
