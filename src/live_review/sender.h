#pragma once
/// Sends the outbox on the task runner and takes the results back on the main thread (EG-LR-3, EG-LR-5).
/// ergo_live_review internal.

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "ergo/live_review/outbox.h"
#include "ergo/live_review/task_runner.h"
#include "ergo/live_review/transport.h"

namespace ergo::live_review::detail {

class Sender {
public:
    Sender(std::string outbox_dir, ITransport* transport, std::shared_ptr<ITaskRunner> runner);

    /// Queues what an earlier run left in the outbox (sent once at start-up, §5.3).
    void load_existing() { outbox_.load_existing(); }

    Outbox&       outbox() { return outbox_; }
    const Outbox& outbox() const { return outbox_; }

    /// Takes the results that arrived, then posts every due entry to `url`. `url` empty = nothing is sent.
    void tick(double now, const std::string& url, const std::string& token);

    /// The id Pf returned for the last delivered submission ("" until one is delivered).
    const std::string& last_task_id() const { return last_task_id_; }

private:
    struct Result {
        std::string       id;
        TransportResponse response;
    };
    struct ResultBox {
        std::mutex          mutex;
        std::vector<Result> results;
    };

    Outbox                       outbox_;
    ITransport*                  transport_;
    std::shared_ptr<ITaskRunner> runner_;
    std::shared_ptr<ResultBox>   box_;
    std::string                  last_task_id_;
};

/// The "id" member of Pf's JSON response (64 KiB at most), or "".
std::string task_id_from_response(const std::string& body);

} // namespace ergo::live_review::detail
