#include "ergo/situation/facts.h"

#include <utility>

namespace ergo::situation {

bool Facts::set(const std::string& name, Value value) {
    auto it = values_.find(name);
    if (it != values_.end()) {
        it->second = std::move(value);
        return true;
    }
    if (name.empty() || values_.size() >= kMaxFacts) return false;
    values_.emplace(name, std::move(value));
    return true;
}

void Facts::clear(const std::string& name) { values_.erase(name); }

void Facts::clear_all() { values_.clear(); }

const Value* Facts::get(const std::string& name) const {
    if (!overrides_.empty()) {
        const auto o = overrides_.find(name);
        if (o != overrides_.end()) return &o->second;
    }
    const auto it = values_.find(name);
    return it == values_.end() ? nullptr : &it->second;
}

bool Facts::set_override(const std::string& name, Value value) {
    if (!dev_build() || name.empty()) return false;
    auto it = overrides_.find(name);
    if (it != overrides_.end()) {
        it->second = std::move(value);
        return true;
    }
    if (overrides_.size() >= kMaxFacts) return false;
    overrides_.emplace(name, std::move(value));
    return true;
}

void Facts::clear_override(const std::string& name) { overrides_.erase(name); }

void Facts::clear_overrides() { overrides_.clear(); }

bool Facts::is_overridden(const std::string& name) const { return overrides_.count(name) != 0; }

void Facts::for_each(const std::function<void(const std::string&, const Value&, bool)>& fn) const {
    auto v = values_.begin();
    auto o = overrides_.begin();
    while (v != values_.end() || o != overrides_.end()) {
        if (o == overrides_.end() || (v != values_.end() && v->first < o->first)) {
            fn(v->first, v->second, false);
            ++v;
        } else {
            if (v != values_.end() && v->first == o->first) ++v;
            fn(o->first, o->second, true);
            ++o;
        }
    }
}

std::size_t Facts::size() const {
    std::size_t n = values_.size();
    for (const auto& o : overrides_) {
        if (values_.count(o.first) == 0) ++n;
    }
    return n;
}

} // namespace ergo::situation
