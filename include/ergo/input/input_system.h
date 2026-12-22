#pragma once

#include "ergo/input/types.h"
#include "ergo/input/mouse_device.h"
#include "ergo/input/keyboard_device.h"
#include "ergo/input/gamepad_device.h"
#include "ergo/input/usb_device.h"
#include "ergo/input/polling_thread.h"
#include "ergo/input/block_registry.h"
#include "ergo/input/block_token.h"
#include <functional>
#include <vector>
#include <memory>
#include <string_view>

namespace ergo::input {

using DeviceConnectionCallback = std::function<void(DeviceType, DeviceIndex, bool /*connected*/)>;

class InputSystem {
public:
    InputSystem();
    ~InputSystem();

    void initialize(const InputConfig& config);
    void shutdown();

    void beginFrame();
    void endFrame();

    MouseDevice* mouse();
    KeyboardDevice* keyboard();
    GamepadDevice* gamepad();
    UsbDevice* usb();

    const MouseDevice* mouse() const;
    const KeyboardDevice* keyboard() const;
    const GamepadDevice* gamepad() const;
    const UsbDevice* usb() const;

    SubscriptionHandle onDeviceConnection(DeviceConnectionCallback callback);
    void removeDeviceConnectionCallback(SubscriptionHandle handle);

    void notifyDeviceConnected(DeviceType type, DeviceIndex index);
    void notifyDeviceDisconnected(DeviceType type, DeviceIndex index);

    const InputConfig& config() const;

    // --- Blocking the game's input (live review red-pen mode, D14) ---
    // Each call adds one independent request; the block holds while at least
    // one token is alive (EG-IN-4). The switch takes effect at the next
    // beginFrame(), also with ThreadMode::Independent, so a frame never sees
    // the state change halfway. Devices keep polling and connection
    // notifications keep flowing while blocked.
    [[nodiscard]] BlockToken requestBlock(std::string_view reason);
    /// Block state of the current frame (as of the last beginFrame()).
    bool isBlocked() const;
    /// Live requests right now (may differ from isBlocked() until beginFrame()).
    std::size_t blockRequestCount() const;

private:
    InputConfig config_;
    std::unique_ptr<MouseDevice> mouse_;
    std::unique_ptr<KeyboardDevice> keyboard_;
    std::unique_ptr<GamepadDevice> gamepad_;
    std::unique_ptr<UsbDevice> usb_;
    std::unique_ptr<PollingThread> pollingThread_;
    std::shared_ptr<BlockRegistry> blockRegistry_ = std::make_shared<BlockRegistry>();
    bool blocked_ = false;

    struct ConnectionSub {
        SubscriptionHandle handle;
        DeviceConnectionCallback callback;
    };
    std::vector<ConnectionSub> connectionCallbacks_;
    SubscriptionHandle nextConnectionHandle_ = 1;
    bool initialized_ = false;
};

} // namespace ergo::input
