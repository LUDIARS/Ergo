#pragma once

/// Facts - the named values the game publishes every tick ("area.name" = "harbor").
/// A development build can override a fact; the override wins over the game's value until it is
/// cleared. In a build without ERGO_SITUATION_DEV the override calls do nothing.
///
/// Thread-compatible: used from the game's tick thread only.

#include "ergo/situation/value.h"

#include <cstddef>
#include <functional>
#include <map>
#include <string>

namespace ergo::situation {

class Facts {
public:
    /// Most facts a Facts object holds (game values and overrides each). set() beyond it is refused.
    static constexpr std::size_t kMaxFacts = 1024;

    bool set(const std::string& name, Value value);
    void clear(const std::string& name);
    void clear_all();

    /// The override when there is one, else the game's value, else nullptr.
    const Value* get(const std::string& name) const;

    /// False (and nothing changes) in a build without ERGO_SITUATION_DEV, or beyond kMaxFacts.
    bool set_override(const std::string& name, Value value);
    void clear_override(const std::string& name);
    void clear_overrides();
    bool is_overridden(const std::string& name) const;
    const std::map<std::string, Value>& overrides() const { return overrides_; }

    /// Every visible fact in name order, with whether an override supplies it.
    void for_each(const std::function<void(const std::string&, const Value&, bool overridden)>& fn) const;
    std::size_t size() const;

private:
    std::map<std::string, Value> values_;
    std::map<std::string, Value> overrides_;
};

} // namespace ergo::situation
