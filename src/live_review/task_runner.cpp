#include "ergo/live_review/task_runner.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace ergo::live_review {

namespace {

class ThreadRunner final : public ITaskRunner {
public:
    ThreadRunner() = default;
    ThreadRunner(const ThreadRunner&)            = delete;
    ThreadRunner& operator=(const ThreadRunner&) = delete;

    ~ThreadRunner() override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            stopping_ = true;
            jobs_.clear();
        }
        wake_.notify_all();
        if (worker_.joinable()) worker_.join();
    }

    void post(std::function<void()> job) override {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_) return;
            jobs_.push_back(std::move(job));
            if (!worker_.joinable()) worker_ = std::thread([this] { run(); });
        }
        wake_.notify_one();
    }

private:
    void run() {
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return stopping_ || !jobs_.empty(); });
                if (stopping_) return;
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }
            job();
        }
    }

    std::mutex                        mutex_;
    std::condition_variable           wake_;
    std::deque<std::function<void()>> jobs_;
    bool                              stopping_ = false;
    std::thread                       worker_;
};

} // namespace

std::shared_ptr<ITaskRunner> make_thread_runner() { return std::make_shared<ThreadRunner>(); }

} // namespace ergo::live_review
