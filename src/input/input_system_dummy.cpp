// input_system_dummy.cpp
// Dummy plug implementation for InputSystem facade.

#include "ergo/input/input_system.h"
#include <memory>
#include <string_view>

namespace ergo::input::dummy {

std::unique_ptr<InputSystem> createDummyInputSystem() {
    auto system = std::make_unique<InputSystem>();
    InputConfig config;
    config.threadMode = ThreadMode::MainSync;
    config.enableMouse = true;
    config.enableKeyboard = true;
    config.enableGamepad = true;
    config.enableUsb = true;
    system->initialize(config);
    return system;
}

// Disabled-build stand-ins for the block requests (EG-IN-5): requestBlock()
// hands out a token that holds nothing, and isBlocked() is always false.
BlockToken requestBlock(InputSystem& /*system*/, std::string_view /*reason*/) {
    return BlockToken{};
}

bool isBlocked(const InputSystem& /*system*/) {
    return false;
}

} // namespace ergo::input::dummy
