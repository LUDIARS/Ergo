#pragma once

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ergo::input {

/// Live "block the game's input" requests of one InputSystem.
///
/// Requests are independent: each acquire() adds one entry and release()
/// removes only that entry, so one requester never lifts another's block.
/// Thread-safe; tokens may be released from any thread.
class BlockRegistry {
public:
    using Id = std::uint32_t;                       // 0 is never issued
    static constexpr std::size_t kMaxReasonBytes = 64;

    /// Adds one request. `reason` is diagnostic only and is cut to kMaxReasonBytes.
    Id acquire(std::string_view reason);

    /// Removes the request. Unknown or already released ids are ignored.
    void release(Id id);

    std::size_t count() const;

    /// Reasons of the live requests, oldest first (diagnostics).
    std::vector<std::string> reasons() const;

private:
    mutable std::mutex mutex_;
    std::vector<std::pair<Id, std::string>> entries_;
    Id nextId_ = 1;
};

} // namespace ergo::input
