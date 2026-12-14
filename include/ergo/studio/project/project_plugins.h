#pragma once
/// The open project's plugin set (domain.h) as the host's selection: the plugins its
/// domain and its profile's "plugins" name. Worked out again when the open project
/// changes; the domain files are read again at that moment, so an edited file applies on
/// the next open.
#include "ergo/studio/host/plugin_selection.h"
#include "ergo/studio/project/domain.h"
#include "ergo/studio/project/open_project.h"

#include <functional>
#include <mutex>
#include <set>

namespace ergo::studio::project {

class ProjectPlugins final : public host::IPluginSelection {
public:
    using DomainLoader = std::function<DomainSet()>;

    /// `open` outlives this. `loaded`: every plugin id the Studio loaded, in load order.
    ProjectPlugins(const OpenProject& open, DomainLoader domains, std::vector<std::string> loaded);

    bool     enabled(const std::string& plugin_id) const override;
    uint64_t revision() const override { return open_.revision(); }

    /// The plan for the open project (no project: not curated, everything enabled).
    PluginPlan plan() const;
    /// The domain files as they are on disk now (their errors included).
    DomainSet domains() const;

private:
    void refresh_locked() const;

    const OpenProject&       open_;
    DomainLoader             load_;
    std::vector<std::string> loaded_;

    mutable std::mutex            mutex_;
    mutable uint64_t              seen_ = ~uint64_t{0};
    mutable PluginPlan            plan_;
    mutable DomainSet             domains_;
    mutable std::set<std::string> enabled_;
};

} // namespace ergo::studio::project
