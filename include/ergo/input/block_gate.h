#pragma once

#include <atomic>

namespace ergo::input {

/// Frame-boundary switch of one device's block state.
///
/// request() may be called at any time; the effective state only changes in
/// commit(), which the device calls from swapBuffers() (the frame boundary), so
/// what a frame reads never changes mid-frame. blocked() is safe to read from
/// a polling thread.
class BlockGate {
public:
    enum class Transition { None, Enter, Exit };

    void request(bool blocked) noexcept;
    Transition commit() noexcept;
    bool blocked() const noexcept;

private:
    std::atomic<bool> requested_{false};
    std::atomic<bool> blocked_{false};
};

} // namespace ergo::input
