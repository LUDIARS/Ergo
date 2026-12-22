#include "pause_control.h"

namespace ergo::live_review::detail {

PauseControl::PauseControl(IPauseSource* source, IInputGate* gate) : source_(source), gate_(gate) {}

PauseControl::~PauseControl() { release_all(); }

std::uint32_t PauseControl::acquire(const char* reason) {
    if (source_ == nullptr) {
        can_pause_ = false;
        return 0;
    }
    const std::uint32_t token = source_->acquire(reason);
    if (token == 0) can_pause_ = false;
    return token;
}

bool PauseControl::set_user_paused(bool paused) {
    if (paused) {
        if (user_token_ != 0) return true;
        user_token_ = acquire("live_review.user_pause");
        return user_token_ != 0;
    }
    if (user_token_ != 0 && source_ != nullptr) source_->release(user_token_);
    user_token_ = 0;
    return true;
}

void PauseControl::enter_redline(bool auto_pause) {
    if (redline_) return;
    redline_ = true;
    if (gate_ != nullptr) gate_->set_blocked(true);
    if (auto_pause && redline_token_ == 0) redline_token_ = acquire("live_review.redline_pause");
}

void PauseControl::exit_redline() {
    if (redline_token_ != 0 && source_ != nullptr) source_->release(redline_token_);
    redline_token_ = 0;
    if (redline_) {
        redline_ = false;
        if (gate_ != nullptr) gate_->set_blocked(false);
    }
}

void PauseControl::release_all() {
    exit_redline();
    set_user_paused(false);
}

bool PauseControl::paused() const { return source_ != nullptr && source_->is_paused(); }

bool PauseControl::paused_by_others() const {
    if (source_ == nullptr) return false;
    const std::size_t own = (user_token_ != 0 ? 1u : 0u) + (redline_token_ != 0 ? 1u : 0u);
    return source_->pause_count() > own;
}

double PauseControl::world_time_seconds() const {
    return source_ != nullptr ? source_->world_time_seconds() : 0.0;
}

} // namespace ergo::live_review::detail
