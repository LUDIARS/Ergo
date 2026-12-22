#pragma once
/// Where the session sends from (EG-LR-5: never on the frame).

#include <functional>
#include <memory>

namespace ergo::live_review {

class ITaskRunner {
public:
    virtual ~ITaskRunner() = default;
    virtual void post(std::function<void()> job) = 0;
};

/// One worker thread, started by the first post(). Destroying it drops jobs not yet started and waits for
/// the running one (a request gives up after 10 s, §11).
std::shared_ptr<ITaskRunner> make_thread_runner();

} // namespace ergo::live_review
