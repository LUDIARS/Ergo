// ergo_live_review_input: InputSystemGate holds at most one block request of the InputSystem and leaves the
// requests of others alone (§5.5, EG-IN-4). Session drives it through every way out of redline mode.
#include <memory>

#include "ergo/input/input_system.h"
#include "ergo/live_review/input_gate.h"
#include "ergo/live_review/session.h"
#include "fakes.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;

TEST(LiveReviewInputGate, HoldsOneRequestAndReleasesIt) {
    ergo::input::InputSystem input;
    InputSystemGate gate(input);
    EXPECT_FALSE(gate.blocked());
    gate.set_blocked(true);
    gate.set_blocked(true);  // repeated calls do not stack
    EXPECT_TRUE(gate.blocked());
    EXPECT_EQ(input.blockRequestCount(), 1u);
    input.beginFrame();
    EXPECT_TRUE(input.isBlocked());
    gate.set_blocked(false);
    EXPECT_EQ(input.blockRequestCount(), 0u);
    input.beginFrame();
    EXPECT_FALSE(input.isBlocked());
}

TEST(LiveReviewInputGate, LeavesOtherRequestsAlone) {
    ergo::input::InputSystem input;
    auto other = input.requestBlock("other");
    {
        InputSystemGate gate(input);
        gate.set_blocked(true);
        EXPECT_EQ(input.blockRequestCount(), 2u);
        gate.set_blocked(false);
        EXPECT_EQ(input.blockRequestCount(), 1u);
        gate.set_blocked(true);
    }  // the destructor releases its own request only
    EXPECT_EQ(input.blockRequestCount(), 1u);
    other.release();
    EXPECT_EQ(input.blockRequestCount(), 0u);
}

TEST(LiveReviewInputGate, SessionBlocksWhileInRedline) {
    ergo::input::InputSystem input;
    InputSystemGate gate(input);
    lrtest::FakePause pause;
    Config c;
    c.enabled       = true;
    c.praeforma_url = "https://pf.example.com";
    c.project_id    = "proj";
    c.storage_dir   = lrtest::fresh_dir("input_gate");
    SessionDeps d;
    d.pause      = &pause;
    d.input_gate = &gate;
    d.runner     = std::make_shared<lrtest::InlineRunner>();
    {
        Session s(c, d);
        EXPECT_TRUE(s.status().input_gate_available);
        s.enter_redline();
        EXPECT_EQ(input.blockRequestCount(), 1u);
        s.exit_redline();
        EXPECT_EQ(input.blockRequestCount(), 0u);
        s.enter_redline();
        s.discard();
        EXPECT_EQ(input.blockRequestCount(), 0u);
        s.enter_redline();
    }  // the session's end unblocks too
    EXPECT_EQ(input.blockRequestCount(), 0u);
}
