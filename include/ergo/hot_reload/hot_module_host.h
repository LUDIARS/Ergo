#pragma once
/// HotModuleHost — runs a game logic module (ergo_hot_api.h) on a host-owned state and swaps the module
/// for a rebuilt one at a tick boundary, keeping the state (spec/module/hot_reload.md).
///
///   HotModuleHost host({"build/landing_game.dll", "build/.hot", {sizeof(GameState), alignof(GameState)}}, api);
///   host.load_initial();                       // first generation + init_state
///   loop:
///     if (watch.poll()) host.stage_reload();   // load + check the new build now, outside the tick
///     host.apply_pending();                    // tick boundary: swap if a checked module is waiting
///     host.tick(tick, dt);
///
/// A module that fails to copy, load, export the entry point, or pass check_module() never replaces the
/// running one: the old module keeps running with the same state, and the report says why (with
/// needs_full_rebuild for an ABI / state layout change, which only a full rebuild of the host resolves).
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "ergo/hot_reload/ergo_hot_api.h"
#include "ergo/hot_reload/module_check.h"

namespace ergo::hot_reload {

namespace detail {
class LoadedModule;
}

struct HostOptions {
    std::filesystem::path module_file;  ///< the build output (never loaded in place; copied per generation)
    std::filesystem::path shadow_dir;   ///< where the per-generation copies go (created when missing)
    StateLayout           layout;       ///< sizeof / alignof of the host's game state
};

enum class ReloadStatus {
    Applied,         ///< a new module runs from this tick on
    Pending,         ///< checked and waiting for the next tick boundary
    KeptOld,         ///< refused; the previous module keeps running
    NothingPending,  ///< apply_pending() with no checked module waiting
};

struct ReloadReport {
    ReloadStatus  status = ReloadStatus::NothingPending;
    std::string   code;                   ///< "ok", "copy_failed", "load_failed", "no_entry_point", or a check code
    std::string   message;                ///< human-readable reason (empty when ok)
    bool          needs_full_rebuild = false;
    std::uint64_t generation = 0;         ///< the generation running after this call (0 = none yet)
};

const char* reload_status_name(ReloadStatus status);

class HotModuleHost {
public:
    /// `api` is copied; its ctx must outlive the host.
    HotModuleHost(HostOptions options, const ErgoHostApi& api);
    ~HotModuleHost();
    HotModuleHost(const HotModuleHost&)            = delete;
    HotModuleHost& operator=(const HotModuleHost&) = delete;

    /// Load generation 1, allocate the state and call init_state. status is Applied or KeptOld (then there is
    /// no module and tick() does nothing). Call once.
    ReloadReport load_initial();

    /// Load and check the current build output as the next generation. Pending on success (replacing an
    /// earlier pending one), KeptOld on failure. Never touches the running module or the state.
    ReloadReport stage_reload();

    /// The tick boundary: swap in the pending module, if any, and call its on_reloaded. The old generation
    /// is unloaded here (no call into it can be in progress between ticks).
    ReloadReport apply_pending();

    /// Advance the running module one tick. No-op without a module.
    void tick(std::uint64_t tick, float dt);

    [[nodiscard]] bool          has_module() const noexcept;
    [[nodiscard]] bool          has_pending() const noexcept { return pending_ != nullptr; }
    [[nodiscard]] std::uint64_t generation() const noexcept { return generation_; }
    [[nodiscard]] const char*   module_name() const noexcept;

    /// The host-owned state (null before a successful load_initial()).
    [[nodiscard]] void*       state() noexcept { return state_; }
    [[nodiscard]] const void* state() const noexcept { return state_; }

    /// Typed view of the state; null when T's layout is not the one the host was created with.
    template <class T>
    [[nodiscard]] T* state_as() noexcept {
        return (sizeof(T) == options_.layout.size && alignof(T) == options_.layout.align)
                   ? static_cast<T*>(state()) : nullptr;
    }

private:
    ReloadReport load_generation(std::unique_ptr<detail::LoadedModule>& out);

    HostOptions                           options_;
    ErgoHostApi                           api_;
    std::vector<std::byte>                state_storage_;  ///< the state's bytes, with alignment slack
    void*                                 state_ = nullptr;  ///< aligned start of the state inside state_storage_
    std::unique_ptr<detail::LoadedModule> current_;
    std::unique_ptr<detail::LoadedModule> pending_;
    std::uint64_t                         generation_         = 0;  ///< running generation
    std::uint64_t                         pending_generation_ = 0;  ///< generation of pending_
    std::uint64_t                         next_generation_    = 1;  ///< number for the next copy
};

} // namespace ergo::hot_reload
