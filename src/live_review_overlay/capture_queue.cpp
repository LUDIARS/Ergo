/// Capture requests between IFrameCapture::request and the render thread (§5.2).
#include "capture_queue.h"

#include <utility>

namespace ergo::live_review::detail {

void CaptureQueue::request(Done done) {
    if (!done) return;
    std::lock_guard<std::mutex> lock(mu_);
    waiting_.push_back(std::move(done));
}

bool CaptureQueue::consume_request() {
    std::lock_guard<std::mutex> lock(mu_);
    if (waiting_.empty() || !in_flight_.empty()) return false;
    in_flight_.swap(waiting_);
    return true;
}

std::vector<CaptureQueue::Done> CaptureQueue::take_in_flight() {
    std::lock_guard<std::mutex> lock(mu_);
    std::vector<Done> taken;
    taken.swap(in_flight_);
    return taken;
}

void CaptureQueue::publish(const Image& image) {
    // Callbacks run outside the lock: they may request the next capture.
    for (auto& callback : take_in_flight()) callback(image);
}

void CaptureQueue::publish_failure() {
    for (auto& callback : take_in_flight()) callback(std::nullopt);
}

void CaptureQueue::fail_all() {
    std::vector<Done> all;
    {
        std::lock_guard<std::mutex> lock(mu_);
        all.swap(in_flight_);
        for (auto& waiter : waiting_) all.push_back(std::move(waiter));
        waiting_.clear();
    }
    for (auto& callback : all) callback(std::nullopt);
}

bool CaptureQueue::in_flight() const {
    std::lock_guard<std::mutex> lock(mu_);
    return !in_flight_.empty();
}

std::size_t CaptureQueue::waiting() const {
    std::lock_guard<std::mutex> lock(mu_);
    return waiting_.size();
}

} // namespace ergo::live_review::detail
