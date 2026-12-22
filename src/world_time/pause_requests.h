#pragma once

/// Internal to ergo_world_time: the set of live "stop world time" requests.
/// Each request is independent (EG-WT-2): releasing one never releases
/// another. Not thread-safe (world_time is main-thread only).

#include "ergo/world_time/world_time.h"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::world_time::detail {

class PauseRequests {
public:
    /// Maximum bytes of `reason` kept per request (diagnostics only).
    static constexpr std::size_t kMaxReasonBytes = 64;

    /// Add one request and return its token (never 0).
    PauseToken acquire(std::string_view reason);

    /// Drop the request `token`. Idempotent: 0, unknown and already
    /// released tokens are ignored.
    void release(PauseToken token);

    bool        any() const { return !entries_.empty(); }
    std::size_t count() const { return entries_.size(); }

private:
    struct Entry {
        PauseToken  token;
        std::string reason;
    };

    bool       in_use(PauseToken token) const;
    PauseToken next_token();

    std::vector<Entry> entries_;
    PauseToken         last_token_ = 0;
};

/// `reason` cut to at most `max_bytes`, backing off so a UTF-8 sequence is
/// not split.
std::string truncate_reason(std::string_view reason, std::size_t max_bytes);

} // namespace ergo::world_time::detail
