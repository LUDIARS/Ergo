#include "ergo/hot_reload/module_check.h"

#include <utility>

namespace ergo::hot_reload {

namespace {

CheckResult fail(CheckCode code, std::string message) { return CheckResult{code, std::move(message)}; }

std::string pair_text(const char* what, std::uint32_t host, std::uint32_t module) {
    return std::string(what) + ": host " + std::to_string(host) + ", module " + std::to_string(module);
}

} // namespace

CheckResult check_module(const ErgoGameModule* module, const StateLayout& host_layout) {
    if (module == nullptr) {
        return fail(CheckCode::NoModule, "the module's entry point returned null");
    }
    if (module->abi_version != ERGO_HOT_ABI_VERSION) {
        return fail(CheckCode::AbiVersionMismatch,
                    pair_text("abi_version", ERGO_HOT_ABI_VERSION, module->abi_version));
    }
    if (module->state_size != host_layout.size) {
        return fail(CheckCode::StateSizeMismatch, pair_text("state_size", host_layout.size, module->state_size));
    }
    if (module->state_align != host_layout.align) {
        return fail(CheckCode::StateAlignMismatch,
                    pair_text("state_align", host_layout.align, module->state_align));
    }
    if (module->init_state == nullptr || module->tick == nullptr) {
        return fail(CheckCode::MissingFunction, "init_state and tick are required");
    }
    return CheckResult{};
}

const char* check_code_name(CheckCode code) {
    switch (code) {
    case CheckCode::Ok:                 return "ok";
    case CheckCode::NoModule:           return "no_module";
    case CheckCode::AbiVersionMismatch: return "abi_version_mismatch";
    case CheckCode::StateSizeMismatch:  return "state_size_mismatch";
    case CheckCode::StateAlignMismatch: return "state_align_mismatch";
    case CheckCode::MissingFunction:    return "missing_function";
    }
    return "unknown";
}

} // namespace ergo::hot_reload
