#pragma once
/// The project the Studio has open: none or one, and a revision bumped on
/// every open / close so readers (the declaration, the plugins' profile
/// source) can tell that it changed. Thread safe: HTTP threads open and close,
/// the UI thread and plugins read.
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::project {

struct ProjectRef {
    std::string source;   ///< profile file, absolute
    std::string name;
    std::string root;
    std::string style;    ///< project_style.h name ("" = unknown)
    std::string domain;   ///< the profile's "domain" (domain.h: lesson, game, cglive, ...; "" = none)
    std::vector<std::string> plugins;   ///< the profile's "plugins" ids, added to the domain's set
    std::map<std::string, std::string> plugin_sources;   ///< id -> the profile's install source (plugin_source.h form)
};

class OpenProject {
public:
    std::optional<ProjectRef> current() const;
    uint64_t                  revision() const { return revision_.load(); }

    void open(ProjectRef project);
    /// False when nothing was open.
    bool close();

private:
    mutable std::mutex        mutex_;
    std::optional<ProjectRef> current_;
    std::atomic<uint64_t>     revision_{0};
};

} // namespace ergo::studio::project
