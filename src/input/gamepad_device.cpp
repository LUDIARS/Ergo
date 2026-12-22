#include "ergo/input/gamepad_device.h"
#include <cmath>
#include <algorithm>
#include <utility>
#include <vector>

namespace ergo::input {

GamepadDevice::GamepadDevice() = default;
GamepadDevice::~GamepadDevice() = default;

void GamepadDevice::initialize() { initialized_ = true; }
void GamepadDevice::shutdown() { initialized_ = false; }

void GamepadDevice::poll() {
    // Platform-specific polling would go here.
}

void GamepadDevice::swapBuffers() {
    constexpr uint16_t kButtonCount = static_cast<uint16_t>(GamepadButton::Count);
    const auto transition = gate_.commit();
    const bool blocked = gate_.blocked();
    for (DeviceIndex i = 0; i < kMaxDevices; ++i) {
        if (!devices_[i].connected) continue;
        auto& dev = devices_[i];
        dev.prevState = dev.visible;
        dev.buffer.swap();
        const State& raw = dev.buffer.read();

        if (transition == BlockGate::Transition::Enter) {
            // EG-IN-2: what the game saw held is released exactly once; rumble stops.
            emitReleasesOf(i, dev.prevState.buttons);
            dev.held.clear();
            dev.vibration = VibrationParams{};
            // Platform-specific vibration stop would go here.
        } else if (transition == BlockGate::Transition::Exit) {
            // EG-IN-3: buttons still held stay up until released once.
            std::vector<uint32_t> heldCodes;
            for (uint16_t b = 0; b < kButtonCount; ++b) {
                if ((raw.buttons >> b) & 1u) heldCodes.push_back(b);
            }
            dev.held.capture(std::move(heldCodes));
        } else {
            dev.held.retain([&raw](uint32_t b) { return ((raw.buttons >> b) & 1u) != 0; });
        }

        if (blocked) {
            // EG-IN-1: neutral — no buttons, sticks and triggers at 0.
            dev.visible = State{};
        } else {
            dev.visible = raw;
            for (uint16_t b = 0; b < kButtonCount; ++b) {
                if (dev.held.suppressed(b)) dev.visible.buttons &= ~(1u << b);
            }
        }
    }
}

bool GamepadDevice::isConnected(DeviceIndex index) const {
    if (index >= kMaxDevices) return false;
    return devices_[index].connected;
}

bool GamepadDevice::isButtonDown(GamepadButton button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    return (devices_[index].visible.buttons >> static_cast<uint16_t>(button)) & 1;
}

bool GamepadDevice::isButtonPressed(GamepadButton button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    uint16_t bit = static_cast<uint16_t>(button);
    bool cur = (devices_[index].visible.buttons >> bit) & 1;
    bool prev = (devices_[index].prevState.buttons >> bit) & 1;
    return cur && !prev;
}

bool GamepadDevice::isButtonReleased(GamepadButton button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    uint16_t bit = static_cast<uint16_t>(button);
    bool cur = (devices_[index].visible.buttons >> bit) & 1;
    bool prev = (devices_[index].prevState.buttons >> bit) & 1;
    return !cur && prev;
}

float GamepadDevice::axisValue(uint8_t axis, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected || axis >= kMaxAxes) return 0.0f;
    return applyDeadZone(devices_[index].visible.axes[axis], devices_[index].deadZone);
}

Vec2f GamepadDevice::leftStick(DeviceIndex index) const {
    return {axisValue(0, index), axisValue(1, index)};
}

Vec2f GamepadDevice::rightStick(DeviceIndex index) const {
    return {axisValue(2, index), axisValue(3, index)};
}

float GamepadDevice::leftTrigger(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return 0.0f;
    return std::clamp(devices_[index].visible.axes[4], 0.0f, 1.0f);
}

float GamepadDevice::rightTrigger(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return 0.0f;
    return std::clamp(devices_[index].visible.axes[5], 0.0f, 1.0f);
}

void GamepadDevice::setDeadZone(float deadZone, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].deadZone = deadZone;
}

float GamepadDevice::deadZone(DeviceIndex index) const {
    if (index >= kMaxDevices) return 0.0f;
    return devices_[index].deadZone;
}

void GamepadDevice::setVibration(VibrationParams params, DeviceIndex index) {
    if (index >= kMaxDevices || !devices_[index].connected) return;
    if (gate_.blocked()) return;  // EG-IN-2: no rumble while blocked
    devices_[index].vibration = params;
    // Platform-specific vibration API call would go here.
}

float GamepadDevice::batteryLevel(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return 0.0f;
    return devices_[index].batteryLevel;
}

bool GamepadDevice::isWireless(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    return devices_[index].wireless;
}

Observer& GamepadDevice::observer() { return observer_; }
InputBuffer& GamepadDevice::inputBuffer() { return inputBuffer_; }

void GamepadDevice::injectButtonState(uint32_t buttons, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    auto& state = devices_[index].buffer.writableRef();
    uint32_t oldButtons = state.buttons;
    state.buttons = buttons;

    for (uint16_t b = 0; b < static_cast<uint16_t>(GamepadButton::Count); ++b) {
        bool wasDown = (oldButtons >> b) & 1;
        bool isDown = (buttons >> b) & 1;
        if (isDown && !wasDown) {
            emit(index, EventType::Press, b);
        } else if (!isDown && wasDown) {
            emit(index, EventType::Release, b);
        }
    }
}

void GamepadDevice::injectAxis(uint8_t axis, float value, DeviceIndex index) {
    if (index >= kMaxDevices || axis >= kMaxAxes) return;
    devices_[index].buffer.writableRef().axes[axis] = value;
    if (gate_.blocked()) return;  // EG-IN-1
    InputEvent ev{DeviceType::Gamepad, index, EventType::Axis, axis, value, 0, Clock::now()};
    observer_.notify(ev);
}

void GamepadDevice::setBatteryLevel(float level, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].batteryLevel = level;
}

void GamepadDevice::setWireless(bool wireless, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].wireless = wireless;
}

void GamepadDevice::setConnected(bool connected, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].connected = connected;
}

VibrationParams GamepadDevice::lastVibration(DeviceIndex index) const {
    if (index >= kMaxDevices) return {};
    return devices_[index].vibration;
}

void GamepadDevice::setBlocked(bool blocked) { gate_.request(blocked); }
bool GamepadDevice::isBlocked() const { return gate_.blocked(); }

void GamepadDevice::emit(DeviceIndex index, EventType type, uint16_t button) {
    // EG-IN-1: nothing reaches the buffer or observers while blocked.
    if (gate_.blocked()) return;
    // EG-IN-3: the game never saw this press, so it gets no release either.
    if (type == EventType::Release && devices_[index].held.consumeRelease(button)) return;
    if (type == EventType::Press && devices_[index].held.suppressed(button)) return;
    InputEvent ev{DeviceType::Gamepad, index, type, button,
                  type == EventType::Press ? 1.0f : 0.0f, 0, Clock::now()};
    inputBuffer_.push(ev);
    observer_.notify(ev);
}

void GamepadDevice::emitReleasesOf(DeviceIndex index, uint32_t buttons) {
    for (uint16_t b = 0; b < static_cast<uint16_t>(GamepadButton::Count); ++b) {
        if (!((buttons >> b) & 1u)) continue;
        InputEvent ev{DeviceType::Gamepad, index, EventType::Release, b, 0.0f, 0, Clock::now()};
        inputBuffer_.push(ev);
        observer_.notify(ev);
    }
}

float GamepadDevice::applyDeadZone(float value, float dz) const {
    if (std::abs(value) < dz) return 0.0f;
    float sign = value > 0.0f ? 1.0f : -1.0f;
    return sign * (std::abs(value) - dz) / (1.0f - dz);
}

} // namespace ergo::input
