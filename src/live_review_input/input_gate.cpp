/// IInputGate over ergo::input::InputSystem (§5.5).
#include "ergo/live_review/input_gate.h"

#include "ergo/input/input_system.h"

namespace ergo::live_review {

InputSystemGate::InputSystemGate(ergo::input::InputSystem& input) : input_(input) {}

InputSystemGate::~InputSystemGate() { token_.release(); }

void InputSystemGate::set_blocked(bool blocked) {
    if (blocked == token_.valid()) return;  // one request at most: repeated calls do not stack
    if (blocked) {
        token_ = input_.requestBlock("live_review.redline");
    } else {
        token_.release();
    }
}

bool InputSystemGate::blocked() const { return token_.valid(); }

} // namespace ergo::live_review
