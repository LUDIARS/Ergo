#include "ergo/hot_reload/hot_module_host.h"

#include <cstddef>
#include <memory>
#include <utility>

#include "loaded_module.h"

namespace ergo::hot_reload {

namespace {

const char* load_error_code(detail::LoadedModule::Error error) {
    switch (error) {
    case detail::LoadedModule::Error::None:         return "ok";
    case detail::LoadedModule::Error::CopyFailed:   return "copy_failed";
    case detail::LoadedModule::Error::LoadFailed:   return "load_failed";
    case detail::LoadedModule::Error::NoEntryPoint: return "no_entry_point";
    }
    return "unknown";
}

bool valid_layout(const StateLayout& layout) {
    const bool power_of_two = layout.align != 0 && (layout.align & (layout.align - 1)) == 0;
    return layout.size > 0 && power_of_two;
}

} // namespace

const char* reload_status_name(ReloadStatus status) {
    switch (status) {
    case ReloadStatus::Applied:        return "applied";
    case ReloadStatus::Pending:        return "pending";
    case ReloadStatus::KeptOld:        return "kept_old";
    case ReloadStatus::NothingPending: return "nothing_pending";
    }
    return "unknown";
}

HotModuleHost::HotModuleHost(HostOptions options, const ErgoHostApi& api)
    : options_(std::move(options)), api_(api) {}

HotModuleHost::~HotModuleHost() = default;

bool HotModuleHost::has_module() const noexcept { return current_ != nullptr; }

const char* HotModuleHost::module_name() const noexcept {
    if (!current_ || !current_->module() || !current_->module()->name) return "";
    return current_->module()->name;
}

ReloadReport HotModuleHost::load_generation(std::unique_ptr<detail::LoadedModule>& out) {
    ReloadReport report;
    report.generation = generation_;
    detail::LoadedModule::Error error = detail::LoadedModule::Error::None;
    auto loaded = detail::LoadedModule::load(options_.module_file, options_.shadow_dir, next_generation_++, error,
                                             report.message);
    if (!loaded) {
        report.status = ReloadStatus::KeptOld;
        report.code   = load_error_code(error);
        return report;
    }
    const CheckResult check = check_module(loaded->module(), options_.layout);
    if (!check.ok()) {
        report.status             = ReloadStatus::KeptOld;
        report.code               = check_code_name(check.code);
        report.message            = check.message;
        report.needs_full_rebuild = check.needs_full_rebuild();
        return report;  // `loaded` is released here: the refused copy is unloaded and deleted
    }
    out           = std::move(loaded);
    report.status = ReloadStatus::Pending;
    report.code   = "ok";
    return report;
}

ReloadReport HotModuleHost::load_initial() {
    if (current_ || state_) {
        ReloadReport report;
        report.status     = ReloadStatus::KeptOld;
        report.code       = "already_loaded";
        report.message    = "load_initial() was already called";
        report.generation = generation_;
        return report;
    }
    if (!valid_layout(options_.layout)) {
        ReloadReport report;
        report.status  = ReloadStatus::KeptOld;
        report.code    = "invalid_layout";
        report.message = "state size must be > 0 and alignment a power of two";
        return report;
    }
    std::unique_ptr<detail::LoadedModule> loaded;
    ReloadReport report = load_generation(loaded);
    if (!loaded) return report;

    // Zeroed bytes with room to place the state on its alignment (any power of two, also above max_align_t).
    const std::size_t size  = options_.layout.size;
    const std::size_t align = options_.layout.align;
    state_storage_.assign(size + align - 1, std::byte{0});
    void*       aligned = state_storage_.data();
    std::size_t space   = state_storage_.size();
    state_              = std::align(align, size, aligned, space);  // always fits: align - 1 spare bytes

    current_    = std::move(loaded);
    generation_ = next_generation_ - 1;
    current_->module()->init_state(state_, &api_);
    report.status     = ReloadStatus::Applied;
    report.generation = generation_;
    return report;
}

ReloadReport HotModuleHost::stage_reload() {
    std::unique_ptr<detail::LoadedModule> loaded;
    ReloadReport report = load_generation(loaded);
    if (loaded) {  // a newer checked build replaces an older pending one
        pending_            = std::move(loaded);
        pending_generation_ = next_generation_ - 1;
    }
    return report;
}

ReloadReport HotModuleHost::apply_pending() {
    ReloadReport report;
    report.generation = generation_;
    if (!pending_) {
        report.status = ReloadStatus::NothingPending;
        return report;
    }
    if (!state_) {  // no first generation: a pending module cannot be applied to a state that does not exist
        pending_.reset();
        report.status  = ReloadStatus::KeptOld;
        report.code    = "no_state";
        report.message = "load_initial() did not succeed";
        return report;
    }
    current_    = std::move(pending_);  // the previous generation is unloaded and its copy deleted here
    generation_ = pending_generation_;
    if (current_->module()->on_reloaded) current_->module()->on_reloaded(state_, &api_);
    report.status     = ReloadStatus::Applied;
    report.code       = "ok";
    report.generation = generation_;
    return report;
}

void HotModuleHost::tick(std::uint64_t tick, float dt) {
    if (!current_ || !state_) return;
    current_->module()->tick(state_, tick, dt, &api_);
}

} // namespace ergo::hot_reload
