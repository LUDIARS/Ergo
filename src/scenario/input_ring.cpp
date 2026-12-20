#include "ergo/scenario/input_ring.h"

#include <algorithm>

namespace ergo::scenario {

bool InputFrame::empty() const noexcept {
    const auto at_rest = [](float axis) {
        return axis == 0.0f;
    };
    return buttons == 0 && std::all_of(axes.begin(), axes.end(), at_rest);
}

InputRing::InputRing(std::size_t capacity) : frames_(std::max<std::size_t>(capacity, 1)) {}

bool InputRing::push(const InputFrame& frame) {
    if (size_ > 0 && frame.tick <= newest_tick()) {
        return false;
    }
    frames_[head_] = frame;
    head_          = (head_ + 1) % frames_.size();
    size_          = std::min(size_ + 1, frames_.size());
    return true;
}

const InputFrame& InputRing::at(std::size_t age_index) const {
    const std::size_t oldest = (head_ + frames_.size() - size_) % frames_.size();
    return frames_[(oldest + age_index) % frames_.size()];
}

std::uint64_t InputRing::oldest_tick() const noexcept {
    return size_ == 0 ? 0 : at(0).tick;
}

std::uint64_t InputRing::newest_tick() const noexcept {
    return size_ == 0 ? 0 : at(size_ - 1).tick;
}

std::vector<InputFrame> InputRing::range(std::uint64_t first, std::uint64_t last) const {
    std::vector<InputFrame> frames;
    for (std::size_t age = 0; age < size_; ++age) {
        const InputFrame& frame = at(age);
        if (frame.tick >= first && frame.tick <= last) {
            frames.push_back(frame);
        }
    }
    return frames;
}

} // namespace ergo::scenario
