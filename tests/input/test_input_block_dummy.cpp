// EG-IN-5: the disabled build (ergo_input_dummy) offers the same block calls:
// requestBlock() hands out a token that holds nothing, isBlocked() is false.

#include "gtest/gtest.h"
#include "ergo/input/input_system.h"

#include <memory>
#include <string_view>

namespace ergo::input::dummy {
std::unique_ptr<InputSystem> createDummyInputSystem();
BlockToken requestBlock(InputSystem& system, std::string_view reason);
bool isBlocked(const InputSystem& system);
} // namespace ergo::input::dummy

using namespace ergo::input;

TEST(InputBlockDummy, RequestIsNoOp) {
    auto sys = dummy::createDummyInputSystem();
    BlockToken token = dummy::requestBlock(*sys, "red pen");
    EXPECT_FALSE(token.valid());
    sys->beginFrame();
    EXPECT_FALSE(dummy::isBlocked(*sys));
    EXPECT_FALSE(sys->isBlocked());
    EXPECT_EQ(sys->blockRequestCount(), 0u);
    token.release();  // harmless
    EXPECT_FALSE(token.valid());
}
