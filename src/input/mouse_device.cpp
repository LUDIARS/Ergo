#include "ergo/input/mouse_device.h"

#include <utility>
#include <vector>

namespace ergo::input {

MouseDevice::MouseDevice() = default;
MouseDevice::~MouseDevice() = default;

void MouseDevice::initialize() { initialized_ = true; }
void MouseDevice::shutdown() { initialized_ = false; }

void MouseDevice::poll() {
    // Platform-specific polling would go here.
    // In tests we use inject* methods instead.
}

void MouseDevice::swapBuffers() {
    const auto transition = gate_.commit();
    const bool blocked = gate_.blocked();
    for (DeviceIndex i = 0; i < kMaxDevices; ++i) {
        if (!devices_[i].connected) continue;
        auto& dev = devices_[i];
        dev.prevState = dev.visible;
        dev.buffer.swap();
        const State& raw = dev.buffer.read();

        if (transition == BlockGate::Transition::Enter) {
            // EG-IN-2: what the game saw held is released exactly once.
            emitReleasesOf(i, dev.prevState.buttons);
            dev.held.clear();
        } else if (transition == BlockGate::Transition::Exit) {
            // EG-IN-3: buttons still held stay up until released once.
            std::vector<uint32_t> heldCodes;
            for (uint8_t b = 0; b < static_cast<uint8_t>(MouseButton::Count); ++b) {
                if ((raw.buttons >> b) & 1) heldCodes.push_back(b);
            }
            dev.held.capture(std::move(heldCodes));
        } else {
            dev.held.retain([&raw](uint32_t b) { return ((raw.buttons >> b) & 1) != 0; });
        }

        if (blocked) {
            // EG-IN-1: neutral. The cursor stays where the game last saw it.
            dev.visible.buttons = 0;
            dev.visible.delta = {};
            dev.visible.scroll = {};
        } else {
            dev.visible = raw;
            for (uint8_t b = 0; b < static_cast<uint8_t>(MouseButton::Count); ++b) {
                if (dev.held.suppressed(b)) {
                    dev.visible.buttons = static_cast<uint8_t>(dev.visible.buttons & ~(1u << b));
                }
            }
        }
    }
}

bool MouseDevice::isConnected(DeviceIndex index) const {
    if (index >= kMaxDevices) return false;
    return devices_[index].connected;
}

bool MouseDevice::isButtonDown(MouseButton button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    return (devices_[index].visible.buttons >> static_cast<uint8_t>(button)) & 1;
}

bool MouseDevice::isButtonPressed(MouseButton button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    uint8_t bit = static_cast<uint8_t>(button);
    bool cur = (devices_[index].visible.buttons >> bit) & 1;
    bool prev = (devices_[index].prevState.buttons >> bit) & 1;
    return cur && !prev;
}

bool MouseDevice::isButtonReleased(MouseButton button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    uint8_t bit = static_cast<uint8_t>(button);
    bool cur = (devices_[index].visible.buttons >> bit) & 1;
    bool prev = (devices_[index].prevState.buttons >> bit) & 1;
    return !cur && prev;
}

Vec2f MouseDevice::cursorPosition(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return {};
    if (devices_[index].cursorLocked) return devices_[index].lockedPosition;
    return devices_[index].visible.position;
}

Vec2f MouseDevice::moveDelta(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return {};
    return devices_[index].visible.delta;
}

Vec2f MouseDevice::scrollDelta(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return {};
    return devices_[index].visible.scroll;
}

void MouseDevice::setCursorLock(bool locked, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].cursorLocked = locked;
    if (locked) {
        devices_[index].lockedPosition = devices_[index].visible.position;
    }
}

bool MouseDevice::isCursorLocked(DeviceIndex index) const {
    if (index >= kMaxDevices) return false;
    return devices_[index].cursorLocked;
}

Observer& MouseDevice::observer() { return observer_; }
InputBuffer& MouseDevice::inputBuffer() { return inputBuffer_; }

void MouseDevice::injectButtonState(uint8_t buttons, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    auto& state = devices_[index].buffer.writableRef();
    uint8_t oldButtons = state.buttons;
    state.buttons = buttons;

    for (uint8_t b = 0; b < static_cast<uint8_t>(MouseButton::Count); ++b) {
        bool wasDown = (oldButtons >> b) & 1;
        bool isDown = (buttons >> b) & 1;
        if (isDown && !wasDown) {
            emit(index, EventType::Press, b);
        } else if (!isDown && wasDown) {
            emit(index, EventType::Release, b);
        }
    }
}

void MouseDevice::injectPosition(Vec2f pos, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    auto& state = devices_[index].buffer.writableRef();
    state.delta = {pos.x - state.position.x, pos.y - state.position.y};
    state.position = pos;
}

void MouseDevice::injectScroll(Vec2f scroll, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].buffer.writableRef().scroll = scroll;
}

void MouseDevice::setConnected(bool connected, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].connected = connected;
}

void MouseDevice::setBlocked(bool blocked) { gate_.request(blocked); }
bool MouseDevice::isBlocked() const { return gate_.blocked(); }

void MouseDevice::emit(DeviceIndex index, EventType type, uint8_t button) {
    // EG-IN-1: nothing reaches the buffer or observers while blocked.
    if (gate_.blocked()) return;
    // EG-IN-3: the game never saw this press, so it gets no release either.
    if (type == EventType::Release && devices_[index].held.consumeRelease(button)) return;
    if (type == EventType::Press && devices_[index].held.suppressed(button)) return;
    InputEvent ev{DeviceType::Mouse, index, type, button,
                  type == EventType::Press ? 1.0f : 0.0f, 0, Clock::now()};
    inputBuffer_.push(ev);
    observer_.notify(ev);
}

void MouseDevice::emitReleasesOf(DeviceIndex index, uint8_t buttons) {
    for (uint8_t b = 0; b < static_cast<uint8_t>(MouseButton::Count); ++b) {
        if (!((buttons >> b) & 1)) continue;
        InputEvent ev{DeviceType::Mouse, index, EventType::Release, b, 0.0f, 0, Clock::now()};
        inputBuffer_.push(ev);
        observer_.notify(ev);
    }
}

} // namespace ergo::input
