#pragma once
/// Hands captured frames from any thread to the main thread (§5.2: `done` may be called from any thread).
/// ergo_live_review internal.

#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "ergo/live_review/types.h"

namespace ergo::live_review::detail {

class CaptureMailbox {
public:
    struct Delivery {
        std::uint64_t        ticket = 0;
        std::optional<Image> image;
    };

    void put(std::uint64_t ticket, std::optional<Image> image) {
        std::lock_guard<std::mutex> lock(mutex_);
        deliveries_.push_back(Delivery{ticket, std::move(image)});
    }

    std::vector<Delivery> drain() {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<Delivery> out;
        out.swap(deliveries_);
        return out;
    }

private:
    std::mutex            mutex_;
    std::vector<Delivery> deliveries_;
};

} // namespace ergo::live_review::detail
