#include "ergo/studio/project/project_plugins.h"

namespace ergo::studio::project {

ProjectPlugins::ProjectPlugins(const OpenProject& open, DomainLoader domains, std::vector<std::string> loaded)
    : open_(open), load_(std::move(domains)), loaded_(std::move(loaded)) {}

void ProjectPlugins::refresh_locked() const {
    const uint64_t now = open_.revision();
    if (now == seen_) return;
    seen_ = now;
    const auto current = open_.current();
    if (!current) {
        domains_ = {};
        plan_    = plan_plugins(domains_, "", {}, loaded_);
        plan_.notes = {"no project is open: every loaded plugin is used"};
    } else {
        domains_ = load_ ? load_() : DomainSet{};
        plan_    = plan_plugins(domains_, current->domain, current->plugins, loaded_);
    }
    enabled_ = std::set<std::string>(plan_.enabled.begin(), plan_.enabled.end());
}

bool ProjectPlugins::enabled(const std::string& plugin_id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    refresh_locked();
    return enabled_.count(plugin_id) != 0;
}

PluginPlan ProjectPlugins::plan() const {
    std::lock_guard<std::mutex> lock(mutex_);
    refresh_locked();
    return plan_;
}

DomainSet ProjectPlugins::domains() const {
    return load_ ? load_() : DomainSet{};
}

} // namespace ergo::studio::project
