#pragma once
/// Whether a loaded game module may run on the host's state (pure; no I/O).
#include <cstdint>
#include <string>

#include "ergo/hot_reload/ergo_hot_api.h"

namespace ergo::hot_reload {

/// The state layout the host compiled against (sizeof / alignof of its game state).
struct StateLayout {
    std::uint32_t size  = 0;
    std::uint32_t align = 0;
};

enum class CheckCode {
    Ok,
    NoModule,              ///< the entry point returned null
    AbiVersionMismatch,    ///< ERGO_HOT_ABI_VERSION differs: the module was built against another ergo_hot_api.h
    StateSizeMismatch,     ///< the game state changed size: needs a full rebuild of the host
    StateAlignMismatch,    ///< the game state changed alignment: needs a full rebuild of the host
    MissingFunction,       ///< init_state or tick is null
};

struct CheckResult {
    CheckCode   code = CheckCode::Ok;
    std::string message;  ///< empty when Ok
    [[nodiscard]] bool ok() const noexcept { return code == CheckCode::Ok; }
    /// True for the codes that only a full rebuild of the host can resolve (the ABI safety valve).
    [[nodiscard]] bool needs_full_rebuild() const noexcept {
        return code == CheckCode::AbiVersionMismatch || code == CheckCode::StateSizeMismatch
            || code == CheckCode::StateAlignMismatch;
    }
};

/// Check `module` against the host's ABI version and state layout.
CheckResult check_module(const ErgoGameModule* module, const StateLayout& host_layout);

/// Stable name of a code, for logs and reports ("ok", "abi_version_mismatch", ...).
const char* check_code_name(CheckCode code);

} // namespace ergo::hot_reload
