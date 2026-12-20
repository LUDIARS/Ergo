#pragma once
/// InputRing — the last N ticks of input, in a fixed amount of memory (spec/module/scenario.md).
#include <cstddef>
#include <cstdint>
#include <vector>

#include "ergo/scenario/scenario.h"

namespace ergo::scenario {

/// The input of the most recent `capacity` ticks; pushing past capacity overwrites the oldest tick, so
/// memory stays fixed however long the play session runs.
class InputRing {
public:
    /// `capacity` ticks are kept (at least 1).
    explicit InputRing(std::size_t capacity);

    /// Append the input of the next tick. Ticks must increase; a tick that does not is ignored (false).
    bool push(const InputFrame& frame);

    /// How many ticks are kept now (up to capacity()).
    [[nodiscard]] std::size_t size() const noexcept { return size_; }
    /// How many ticks can be kept.
    [[nodiscard]] std::size_t capacity() const noexcept { return frames_.size(); }
    /// True before the first push().
    [[nodiscard]] bool empty() const noexcept { return size_ == 0; }
    /// The earliest kept tick, 0 when empty.
    [[nodiscard]] std::uint64_t oldest_tick() const noexcept;
    /// The latest kept tick, 0 when empty.
    [[nodiscard]] std::uint64_t newest_tick() const noexcept;

    /// The kept frames with first <= tick <= last, oldest first.
    [[nodiscard]] std::vector<InputFrame> range(std::uint64_t first, std::uint64_t last) const;

private:
    [[nodiscard]] const InputFrame& at(std::size_t age_index) const;  ///< 0 = oldest

    std::vector<InputFrame> frames_;
    std::size_t             head_ = 0;  ///< where the next frame goes
    std::size_t             size_ = 0;
};

} // namespace ergo::scenario
