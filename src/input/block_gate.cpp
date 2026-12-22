#include "ergo/input/block_gate.h"

namespace ergo::input {

void BlockGate::request(bool blocked) noexcept {
    requested_.store(blocked, std::memory_order_relaxed);
}

BlockGate::Transition BlockGate::commit() noexcept {
    const bool want = requested_.load(std::memory_order_relaxed);
    const bool was = blocked_.exchange(want, std::memory_order_acq_rel);
    if (want == was) return Transition::None;
    return want ? Transition::Enter : Transition::Exit;
}

bool BlockGate::blocked() const noexcept {
    return blocked_.load(std::memory_order_acquire);
}

} // namespace ergo::input
