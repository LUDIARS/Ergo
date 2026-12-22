// Block requests of InputSystem (live review red-pen mode, D14 / EG-IN-1..4).
// Driven through the devices' inject* hooks; no hardware needed.

#include "gtest/gtest.h"
#include "ergo/input/input_system.h"

#include <string>
#include <utility>
#include <vector>

using namespace ergo::input;

namespace {

InputConfig allDevices(ThreadMode mode = ThreadMode::MainSync) {
    InputConfig config;
    config.threadMode = mode;
    config.enableMouse = true;
    config.enableKeyboard = true;
    config.enableGamepad = true;
    config.enableUsb = true;
    return config;
}

struct BlockFixture {
    InputSystem sys;
    std::vector<InputEvent> events;

    explicit BlockFixture(ThreadMode mode = ThreadMode::MainSync) {
        sys.initialize(allDevices(mode));
        sys.mouse()->setConnected(true);
        sys.keyboard()->setConnected(true);
        sys.gamepad()->setConnected(true);
        sys.usb()->setConnected(true);
        auto record = [this](const InputEvent& ev) { events.push_back(ev); };
        sys.mouse()->observer().subscribe(record);
        sys.keyboard()->observer().subscribe(record);
        sys.gamepad()->observer().subscribe(record);
        sys.usb()->observer().subscribe(record);
    }

    void holdEverything() {
        sys.mouse()->injectButtonState(1u << static_cast<uint8_t>(MouseButton::Left));
        sys.keyboard()->injectKeyState(KeyCode::W, true);
        sys.gamepad()->injectButtonState(1u << static_cast<uint16_t>(GamepadButton::A));
        sys.usb()->injectButton(3, true);
    }

    void releaseEverything() {
        sys.mouse()->injectButtonState(0);
        sys.keyboard()->injectKeyState(KeyCode::W, false);
        sys.gamepad()->injectButtonState(0);
        sys.usb()->injectButton(3, false);
    }

    std::size_t count(EventType type) const {
        std::size_t n = 0;
        for (const auto& ev : events) n += ev.eventType == type ? 1 : 0;
        return n;
    }

    std::size_t bufferedEvents() {
        return sys.mouse()->inputBuffer().size() + sys.keyboard()->inputBuffer().size() +
               sys.gamepad()->inputBuffer().size() + sys.usb()->inputBuffer().size();
    }

    void clearBuffers() {
        sys.mouse()->inputBuffer().clear();
        sys.keyboard()->inputBuffer().clear();
        sys.gamepad()->inputBuffer().clear();
        sys.usb()->inputBuffer().clear();
        events.clear();
    }
};

} // namespace

// EG-IN-1: every device reads neutral while blocked, and nothing reaches the
// event buffers or observers.
TEST(InputBlock, BlockedDevicesReadNeutral) {
    BlockFixture f;
    f.sys.mouse()->injectPosition({10.0f, 20.0f});
    f.sys.beginFrame();
    auto token = f.sys.requestBlock("red pen");
    f.sys.beginFrame();
    f.clearBuffers();

    f.holdEverything();
    f.sys.mouse()->injectPosition({40.0f, 70.0f});
    f.sys.mouse()->injectScroll({0.0f, 3.0f});
    f.sys.keyboard()->injectKeyState(KeyCode::LShift, true);
    f.sys.keyboard()->injectTextInput(U'x');
    f.sys.gamepad()->injectAxis(0, 0.9f);
    f.sys.gamepad()->injectAxis(5, 1.0f);
    f.sys.usb()->injectAxis(1, 0.5f);
    f.sys.usb()->injectRawReport({1, 2, 3});
    f.sys.beginFrame();

    EXPECT_TRUE(f.sys.isBlocked());
    EXPECT_FALSE(f.sys.mouse()->isButtonDown(MouseButton::Left));
    EXPECT_FALSE(f.sys.mouse()->isButtonPressed(MouseButton::Left));
    EXPECT_FLOAT_EQ(f.sys.mouse()->moveDelta().x, 0.0f);
    EXPECT_FLOAT_EQ(f.sys.mouse()->moveDelta().y, 0.0f);
    EXPECT_FLOAT_EQ(f.sys.mouse()->scrollDelta().y, 0.0f);
    EXPECT_FLOAT_EQ(f.sys.mouse()->cursorPosition().x, 10.0f);  // stays where the game saw it
    EXPECT_FALSE(f.sys.keyboard()->isKeyDown(KeyCode::W));
    EXPECT_FALSE(f.sys.keyboard()->isKeyPressed(KeyCode::W));
    EXPECT_TRUE(f.sys.keyboard()->modifiers() == ModifierFlags::None);
    EXPECT_TRUE(f.sys.keyboard()->textInput().empty());
    EXPECT_EQ(f.sys.keyboard()->keyHoldDuration(KeyCode::W).count(), 0);
    EXPECT_FALSE(f.sys.gamepad()->isButtonDown(GamepadButton::A));
    EXPECT_FLOAT_EQ(f.sys.gamepad()->leftStick().x, 0.0f);
    EXPECT_FLOAT_EQ(f.sys.gamepad()->rightTrigger(), 0.0f);
    EXPECT_FALSE(f.sys.usb()->buttonState(3));
    EXPECT_FLOAT_EQ(f.sys.usb()->axisValue(1), 0.0f);
    EXPECT_TRUE(f.sys.usb()->rawReport().empty());

    EXPECT_EQ(f.events.size(), 0u);
    EXPECT_EQ(f.bufferedEvents(), 0u);
}

// EG-IN-2: entering the block releases what was held exactly once and stops rumble.
TEST(InputBlock, EnteringReleasesHeldOnce) {
    BlockFixture f;
    f.holdEverything();
    f.sys.gamepad()->setVibration({0.5f, 0.5f});
    f.sys.beginFrame();
    EXPECT_TRUE(f.sys.keyboard()->isKeyDown(KeyCode::W));
    f.clearBuffers();

    auto token = f.sys.requestBlock("red pen");
    f.sys.beginFrame();

    EXPECT_TRUE(f.sys.mouse()->isButtonReleased(MouseButton::Left));
    EXPECT_TRUE(f.sys.keyboard()->isKeyReleased(KeyCode::W));
    EXPECT_TRUE(f.sys.gamepad()->isButtonReleased(GamepadButton::A));
    EXPECT_EQ(f.count(EventType::Release), 4u);  // mouse, key, pad, usb
    EXPECT_EQ(f.bufferedEvents(), 4u);
    EXPECT_FLOAT_EQ(f.sys.gamepad()->lastVibration().lowFrequency, 0.0f);
    EXPECT_FLOAT_EQ(f.sys.gamepad()->lastVibration().highFrequency, 0.0f);

    f.sys.gamepad()->setVibration({1.0f, 1.0f});  // ignored while blocked
    EXPECT_FLOAT_EQ(f.sys.gamepad()->lastVibration().lowFrequency, 0.0f);

    f.sys.beginFrame();
    EXPECT_FALSE(f.sys.mouse()->isButtonReleased(MouseButton::Left));
    EXPECT_FALSE(f.sys.keyboard()->isKeyReleased(KeyCode::W));
    EXPECT_FALSE(f.sys.gamepad()->isButtonReleased(GamepadButton::A));
    EXPECT_EQ(f.count(EventType::Release), 4u);  // still only once

    f.releaseEverything();  // physical release while blocked: nothing more
    f.sys.beginFrame();
    EXPECT_EQ(f.count(EventType::Release), 4u);
}

// EG-IN-3: what is still held when the block ends stays up until released
// once; neither a press nor that release reaches the game.
TEST(InputBlock, ExitingDoesNotLeakHeldInput) {
    BlockFixture f;
    auto token = f.sys.requestBlock("red pen");
    f.sys.beginFrame();
    f.holdEverything();  // e.g. the click that closes the red-pen mode
    f.sys.beginFrame();

    token.release();
    f.sys.beginFrame();
    EXPECT_FALSE(f.sys.isBlocked());
    EXPECT_FALSE(f.sys.mouse()->isButtonDown(MouseButton::Left));
    EXPECT_FALSE(f.sys.mouse()->isButtonPressed(MouseButton::Left));
    EXPECT_FALSE(f.sys.keyboard()->isKeyDown(KeyCode::W));
    EXPECT_FALSE(f.sys.keyboard()->isKeyPressed(KeyCode::W));
    EXPECT_FALSE(f.sys.gamepad()->isButtonDown(GamepadButton::A));
    EXPECT_FALSE(f.sys.gamepad()->isButtonPressed(GamepadButton::A));
    EXPECT_FALSE(f.sys.usb()->buttonState(3));

    f.sys.beginFrame();  // still held a frame later: still up
    EXPECT_FALSE(f.sys.keyboard()->isKeyDown(KeyCode::W));

    f.releaseEverything();
    f.sys.beginFrame();
    EXPECT_FALSE(f.sys.keyboard()->isKeyReleased(KeyCode::W));
    EXPECT_FALSE(f.sys.mouse()->isButtonReleased(MouseButton::Left));
    EXPECT_EQ(f.events.size(), 0u);
    EXPECT_EQ(f.bufferedEvents(), 0u);

    f.holdEverything();  // a fresh press after the release counts again
    f.sys.beginFrame();
    EXPECT_TRUE(f.sys.mouse()->isButtonPressed(MouseButton::Left));
    EXPECT_TRUE(f.sys.keyboard()->isKeyPressed(KeyCode::W));
    EXPECT_TRUE(f.sys.gamepad()->isButtonPressed(GamepadButton::A));
    EXPECT_TRUE(f.sys.usb()->buttonState(3));
    EXPECT_EQ(f.count(EventType::Press), 4u);
}

// EG-IN-4: requests are independent; releasing one keeps the others.
TEST(InputBlock, RequestsAreIndependent) {
    BlockFixture f;
    auto a = f.sys.requestBlock("live review");
    auto b = f.sys.requestBlock("other tool");
    EXPECT_EQ(f.sys.blockRequestCount(), 2u);
    f.sys.beginFrame();
    EXPECT_TRUE(f.sys.isBlocked());

    a.release();
    a.release();  // idempotent: does not take b's request with it
    EXPECT_EQ(f.sys.blockRequestCount(), 1u);
    f.sys.beginFrame();
    EXPECT_TRUE(f.sys.isBlocked());
    EXPECT_TRUE(f.sys.keyboard()->isBlocked());

    {
        BlockToken moved = std::move(b);
        EXPECT_TRUE(moved.valid());
        EXPECT_EQ(f.sys.blockRequestCount(), 1u);
    }  // destroyed -> released
    EXPECT_EQ(f.sys.blockRequestCount(), 0u);
    f.sys.beginFrame();
    EXPECT_FALSE(f.sys.isBlocked());
    EXPECT_FALSE(f.sys.mouse()->isBlocked());
}

// EG-IN-4: without any request everything behaves as before.
TEST(InputBlock, NoRequestKeepsBehaviour) {
    BlockFixture f;
    f.holdEverything();
    f.sys.keyboard()->injectTextInput(U'a');
    f.sys.beginFrame();
    EXPECT_FALSE(f.sys.isBlocked());
    EXPECT_TRUE(f.sys.mouse()->isButtonPressed(MouseButton::Left));
    EXPECT_TRUE(f.sys.keyboard()->isKeyPressed(KeyCode::W));
    EXPECT_TRUE(f.sys.gamepad()->isButtonPressed(GamepadButton::A));
    EXPECT_TRUE(f.sys.usb()->buttonState(3));
    EXPECT_EQ(f.sys.keyboard()->textInput().size(), 1u);
    EXPECT_EQ(f.count(EventType::Press), 4u);
    EXPECT_EQ(f.count(EventType::Text), 1u);
}

// The switch takes effect at beginFrame(), never mid-frame — also with
// ThreadMode::Independent.
TEST(InputBlock, SwitchesOnlyAtFrameBoundary) {
    BlockFixture f(ThreadMode::Independent);
    f.sys.keyboard()->injectKeyState(KeyCode::W, true);
    f.sys.beginFrame();

    auto token = f.sys.requestBlock("red pen");
    EXPECT_FALSE(f.sys.isBlocked());
    EXPECT_TRUE(f.sys.keyboard()->isKeyDown(KeyCode::W));  // same frame: unchanged
    f.sys.beginFrame();
    EXPECT_TRUE(f.sys.isBlocked());
    EXPECT_FALSE(f.sys.keyboard()->isKeyDown(KeyCode::W));

    token.release();
    EXPECT_TRUE(f.sys.isBlocked());  // same frame: still blocked
    EXPECT_FALSE(f.sys.keyboard()->isKeyDown(KeyCode::W));
    f.sys.beginFrame();
    EXPECT_FALSE(f.sys.isBlocked());
}

// Device connection notifications still arrive while blocked.
TEST(InputBlock, ConnectionNotificationsFlowWhileBlocked) {
    BlockFixture f;
    auto token = f.sys.requestBlock("red pen");
    f.sys.beginFrame();
    int notified = 0;
    f.sys.onDeviceConnection([&](DeviceType, DeviceIndex, bool) { ++notified; });
    f.sys.notifyDeviceConnected(DeviceType::Gamepad, 1);
    f.sys.notifyDeviceDisconnected(DeviceType::Gamepad, 1);
    EXPECT_EQ(notified, 2);
}

// A token may outlive its InputSystem without touching freed memory.
TEST(InputBlock, TokenOutlivesSystem) {
    BlockToken token;
    {
        InputSystem sys;
        sys.initialize(allDevices());
        token = sys.requestBlock("red pen");
        EXPECT_TRUE(token.valid());
    }
    token.release();
    EXPECT_FALSE(token.valid());
}

TEST(InputBlock, RegistryCutsReasonAndSkipsUnknownIds) {
    BlockRegistry registry;
    const std::string longReason(200, 'r');
    auto id = registry.acquire(longReason);
    EXPECT_NE(id, 0u);
    auto reasons = registry.reasons();
    ASSERT_EQ(reasons.size(), 1u);
    EXPECT_EQ(reasons[0].size(), BlockRegistry::kMaxReasonBytes);
    registry.release(0);
    registry.release(id + 100);
    EXPECT_EQ(registry.count(), 1u);
    registry.release(id);
    EXPECT_EQ(registry.count(), 0u);
}
