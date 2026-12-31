/// The no-op plug publishes nothing, but the actor tree behaves like the real one.

#include "gtest/gtest.h"

#include "ergo/actor/actor.h"

#include <memory>

using namespace ergo::actor;

TEST(ActorDummy, ParentAndChildLinksHold) {
    Actor parent("parent");
    {
        Actor child("child", &parent);
        ASSERT_EQ(parent.children().size(), 1u);
        EXPECT_EQ(parent.children()[0], &child);
        EXPECT_EQ(child.parent(), &parent);
    }
    EXPECT_TRUE(parent.children().empty());
}

TEST(ActorDummy, DestroyingParentFirstTurnsChildrenIntoRoots) {
    auto  parent = std::make_unique<Actor>("parent");
    Actor child("child", parent.get());
    parent.reset();
    EXPECT_EQ(child.parent(), nullptr);
}
