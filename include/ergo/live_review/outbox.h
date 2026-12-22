#pragma once
/// Unsent submissions (§5.3 EG-LR-3). Each body is written to <storage_dir>/outbox/<uuid>.json before it is
/// sent, and resent with the same UUID and the same bytes.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ergo/live_review/transport.h"

namespace ergo::live_review {

/// What a response means for the stored body (the §5.3 table).
enum class SendOutcome {
    Delivered,    ///< 201 / 200 (replayed): delete
    Failed,       ///< 400 / 404 / 409 / 413 and other refusals: keep, never resend by itself
    NeedsConfig,  ///< 401 / 403: keep until the settings change (manual resend)
    Retry,        ///< 429 / 5xx / time-out / disconnect: resend with back-off
};

SendOutcome classify_response(const TransportResponse& response);

/// Back-off before resend number `attempt` (1-based): 5 s, 10 s, 20 s, … capped at 1 hour.
double retry_delay_seconds(unsigned attempt);

enum class OutboxState { Queued, Sending, Waiting, Failed, NeedsConfig };

struct OutboxEntry {
    std::string id;           ///< clientSubmissionId
    std::string body;         ///< the exact bytes stored in the file
    OutboxState state = OutboxState::Queued;
    unsigned    attempts = 0;
    double      next_attempt_at = 0.0;  ///< session time (s)
    int         last_status = 0;
    std::string reason;
};

class Outbox {
public:
    static constexpr std::size_t kMaxEntries = 20;
    static constexpr std::size_t kMaxBytes   = 64u * 1024u * 1024u;

    /// `directory` = <storage_dir>/outbox. Nothing is created until the first add().
    explicit Outbox(std::string directory);

    /// Room for one more body of `bytes` (20 entries / 64 MiB, §5.3).
    bool can_accept(std::size_t bytes) const;

    enum class AddResult { Added, Full, WriteFailed };
    /// Writes the file, then queues it for sending.
    AddResult add(const std::string& id, std::string body);

    /// Queues every <uuid>.json already in the directory for one send (start-up). Returns the count.
    std::size_t load_existing();

    /// Marks the entries whose time has come as Sending and returns their ids.
    std::vector<std::string> take_due(double now);

    /// Applies a response to the entry. Delivered removes the file and the entry.
    SendOutcome on_response(const std::string& id, const TransportResponse& response, double now);

    /// Resend every Failed / NeedsConfig / Waiting entry now (the resend button).
    void retry_all();

    /// Drop one entry and its file (the discard button). False for an unknown or Sending entry.
    bool discard(const std::string& id);

    const OutboxEntry* find(const std::string& id) const;
    const std::vector<OutboxEntry>& entries() const { return entries_; }
    std::size_t total_bytes() const;

private:
    std::string path_of(const std::string& id) const;

    std::string              directory_;
    std::vector<OutboxEntry> entries_;
};

} // namespace ergo::live_review
