#include <gtest/gtest.h>

#include "ergo/scenario/input_ring.h"

using ergo::scenario::InputFrame;
using ergo::scenario::InputRing;

namespace {

InputFrame frame_at(std::uint64_t tick, std::uint32_t buttons = 0) {
    InputFrame frame;
    frame.tick    = tick;
    frame.buttons = buttons;
    return frame;
}

} // namespace

TEST(ScenarioInputRing, StartsEmpty) {
    InputRing ring(4);
    EXPECT_TRUE(ring.empty());
    EXPECT_EQ(ring.capacity(), 4u);
    EXPECT_EQ(ring.oldest_tick(), 0u);
    EXPECT_EQ(ring.newest_tick(), 0u);
    EXPECT_TRUE(ring.range(0, 100).empty());
}

TEST(ScenarioInputRing, AZeroCapacityKeepsOneTick) {
    InputRing ring(0);
    EXPECT_EQ(ring.capacity(), 1u);
    EXPECT_TRUE(ring.push(frame_at(1)));
    EXPECT_TRUE(ring.push(frame_at(2)));
    EXPECT_EQ(ring.size(), 1u);
    EXPECT_EQ(ring.oldest_tick(), 2u);
}

TEST(ScenarioInputRing, DropsTheOldestTicksBeyondCapacity) {
    InputRing ring(3);
    for (std::uint64_t tick = 1; tick <= 5; ++tick) {
        EXPECT_TRUE(ring.push(frame_at(tick, static_cast<std::uint32_t>(tick * 10))));
    }
    EXPECT_EQ(ring.size(), 3u);
    EXPECT_EQ(ring.oldest_tick(), 3u);
    EXPECT_EQ(ring.newest_tick(), 5u);
    const auto kept = ring.range(0, 100);
    ASSERT_EQ(kept.size(), 3u);
    EXPECT_EQ(kept[0].tick, 3u);
    EXPECT_EQ(kept[0].buttons, 30u);
    EXPECT_EQ(kept[2].tick, 5u);
    EXPECT_EQ(kept[2].buttons, 50u);
}

TEST(ScenarioInputRing, RangeIsInclusiveAndOldestFirst) {
    InputRing ring(8);
    for (std::uint64_t tick = 10; tick <= 15; ++tick) {
        ring.push(frame_at(tick));
    }
    const auto middle = ring.range(11, 13);
    ASSERT_EQ(middle.size(), 3u);
    EXPECT_EQ(middle[0].tick, 11u);
    EXPECT_EQ(middle[1].tick, 12u);
    EXPECT_EQ(middle[2].tick, 13u);
    EXPECT_TRUE(ring.range(16, 20).empty());
}

TEST(ScenarioInputRing, RefusesATickThatDoesNotIncrease) {
    InputRing ring(4);
    EXPECT_TRUE(ring.push(frame_at(5)));
    EXPECT_FALSE(ring.push(frame_at(5)));
    EXPECT_FALSE(ring.push(frame_at(4)));
    EXPECT_EQ(ring.size(), 1u);
    EXPECT_TRUE(ring.push(frame_at(7)));  // gaps are fine
    EXPECT_EQ(ring.newest_tick(), 7u);
}

TEST(ScenarioInputRing, AFrameWithoutButtonsOrAxesIsEmpty) {
    InputFrame frame;
    EXPECT_TRUE(frame.empty());
    frame.axes[2] = 0.5f;
    EXPECT_FALSE(frame.empty());
    frame.axes[2] = 0.0f;
    frame.buttons = 2;
    EXPECT_FALSE(frame.empty());
}
