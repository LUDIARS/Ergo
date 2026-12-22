#include "ergo/input/held_suppression.h"

#include <algorithm>
#include <utility>

namespace ergo::input {

void HeldSuppression::capture(std::vector<std::uint32_t> heldCodes) {
    std::lock_guard<std::mutex> lock(mutex_);
    codes_ = std::move(heldCodes);
}

void HeldSuppression::clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    codes_.clear();
}

void HeldSuppression::retain(const std::function<bool(std::uint32_t)>& isHeld) {
    std::lock_guard<std::mutex> lock(mutex_);
    codes_.erase(std::remove_if(codes_.begin(), codes_.end(),
                                [&isHeld](std::uint32_t c) { return !isHeld(c); }),
                 codes_.end());
}

bool HeldSuppression::consumeRelease(std::uint32_t code) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = std::find(codes_.begin(), codes_.end(), code);
    if (it == codes_.end()) return false;
    codes_.erase(it);
    return true;
}

bool HeldSuppression::suppressed(std::uint32_t code) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::find(codes_.begin(), codes_.end(), code) != codes_.end();
}

bool HeldSuppression::empty() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return codes_.empty();
}

} // namespace ergo::input
