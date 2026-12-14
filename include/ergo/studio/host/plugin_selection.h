#pragma once
/// Which loaded plugins are in use now. The Studio loads every plugin once; the open
/// project's domain (ergo/studio/project/domain.h) decides which of them it serves and shows.
/// Without a selection every plugin is in use.
#include <cstdint>
#include <string>

namespace ergo::studio::host {

class IPluginSelection {
public:
    virtual ~IPluginSelection() = default;
    /// Read on every request (the open project can change at any time).
    virtual bool enabled(const std::string& plugin_id) const = 0;
    /// Bumped whenever the answer of enabled() may have changed (the tabs rebuild on it).
    virtual uint64_t revision() const = 0;
};

} // namespace ergo::studio::host
