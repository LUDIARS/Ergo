#pragma once
/// The pause requests and the input block a session holds (§5.3 EG-LR-1, §5.5 EG-LR-4).
/// ergo_live_review internal.

#include <cstddef>
#include <cstdint>

#include "ergo/live_review/providers.h"

namespace ergo::live_review::detail {

class PauseControl {
public:
    PauseControl(IPauseSource* source, IInputGate* gate);
    /// Leaves redline mode and releases every request it holds.
    ~PauseControl();

    PauseControl(const PauseControl&)            = delete;
    PauseControl& operator=(const PauseControl&) = delete;

    /// The pause button. False when the source cannot pause (token 0).
    bool set_user_paused(bool paused);
    bool user_paused() const { return user_token_ != 0; }

    /// Blocks input and, with `auto_pause`, takes redline_pause.
    void enter_redline(bool auto_pause);
    /// Releases redline_pause (never user_pause) and lifts the input block.
    void exit_redline();
    /// exit_redline() plus the pause button's request.
    void release_all();

    bool        redline() const { return redline_; }
    bool        paused() const;
    bool        paused_by_others() const;
    bool        can_pause() const { return can_pause_; }
    bool        has_input_gate() const { return gate_ != nullptr; }
    double      world_time_seconds() const;

private:
    std::uint32_t acquire(const char* reason);

    IPauseSource* source_;
    IInputGate*   gate_;
    std::uint32_t user_token_    = 0;
    std::uint32_t redline_token_ = 0;
    bool          redline_       = false;
    bool          can_pause_     = true;
};

} // namespace ergo::live_review::detail
