#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <vector>

namespace ergo::input {

/// Buttons / keys that were held when a block ended (EG-IN-3).
///
/// They read as "not pressed" until physically released once; their release
/// event is swallowed because the game never saw the press. One instance per
/// device index. Thread-safe (the inject path may run on a polling thread).
class HeldSuppression {
public:
    /// Replaces the set with the codes held right now (block exit).
    void capture(std::vector<std::uint32_t> heldCodes);

    /// Drops every code (block enter).
    void clear();

    /// Keeps only the codes `isHeld` still reports as held.
    void retain(const std::function<bool(std::uint32_t)>& isHeld);

    /// True if `code` is suppressed; the code is then dropped from the set,
    /// so the caller swallows that release event.
    bool consumeRelease(std::uint32_t code);

    bool suppressed(std::uint32_t code) const;
    bool empty() const;

private:
    mutable std::mutex mutex_;
    std::vector<std::uint32_t> codes_;
};

} // namespace ergo::input
