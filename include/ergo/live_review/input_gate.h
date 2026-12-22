#pragma once
/// ergo_live_review_input: IInputGate over ergo_input's InputSystem (§5.5). set_blocked(true) holds one block
/// request (InputSystem::requestBlock), set_blocked(false) and the destructor release it. Other requests of the
/// InputSystem are never touched (EG-IN-4). The core does not depend on ergo_input (EG-LR-7).

#include "ergo/input/block_token.h"
#include "ergo/live_review/providers.h"

namespace ergo::input {
class InputSystem;
}

namespace ergo::live_review {

class InputSystemGate final : public IInputGate {
public:
    /// `input` must outlive the gate.
    explicit InputSystemGate(ergo::input::InputSystem& input);
    ~InputSystemGate() override;

    InputSystemGate(const InputSystemGate&)            = delete;
    InputSystemGate& operator=(const InputSystemGate&) = delete;

    void set_blocked(bool blocked) override;
    bool blocked() const;

private:
    ergo::input::InputSystem& input_;
    ergo::input::BlockToken   token_;
};

} // namespace ergo::live_review
