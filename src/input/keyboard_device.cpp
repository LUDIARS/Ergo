#include "ergo/input/keyboard_device.h"

#include <utility>
#include <vector>

namespace ergo::input {

KeyboardDevice::KeyboardDevice() = default;
KeyboardDevice::~KeyboardDevice() = default;

void KeyboardDevice::initialize() { initialized_ = true; }
void KeyboardDevice::shutdown() { initialized_ = false; }

void KeyboardDevice::poll() {
    // Platform-specific polling would go here.
}

void KeyboardDevice::swapBuffers() {
    constexpr size_t kKeyCount = static_cast<size_t>(KeyCode::MaxKey);
    const auto transition = gate_.commit();
    const bool blocked = gate_.blocked();
    for (DeviceIndex i = 0; i < kMaxDevices; ++i) {
        if (!devices_[i].connected) continue;
        auto& dev = devices_[i];
        dev.prevState = dev.visible;
        dev.buffer.swap();

        if (transition == BlockGate::Transition::Enter) {
            // EG-IN-2: what the game saw held is released exactly once.
            emitReleasesOf(i, dev.prevState);
            dev.held.clear();
            // Text typed before the block must not surface after it.
            dev.buffer.writableRef().textBuffer.clear();
        }
        const State& raw = dev.buffer.read();
        if (transition == BlockGate::Transition::Exit) {
            // EG-IN-3: keys still held stay up until released once.
            std::vector<uint32_t> heldCodes;
            for (size_t k = 0; k < kKeyCount; ++k) {
                if (raw.keys.test(k)) heldCodes.push_back(static_cast<uint32_t>(k));
            }
            dev.held.capture(std::move(heldCodes));
        } else if (transition == BlockGate::Transition::None) {
            dev.held.retain([&raw](uint32_t k) { return raw.keys.test(k); });
        }

        if (blocked) {
            // EG-IN-1: neutral — no keys, no modifiers, no text.
            dev.visible = State{};
        } else {
            dev.visible = raw;
            if (!dev.held.empty()) {
                for (size_t k = 0; k < kKeyCount; ++k) {
                    if (dev.visible.keys.test(k) && dev.held.suppressed(static_cast<uint32_t>(k))) {
                        dev.visible.keys.reset(k);
                    }
                }
                updateModifiers(dev.visible);
            }
        }
    }
}

bool KeyboardDevice::isConnected(DeviceIndex index) const {
    if (index >= kMaxDevices) return false;
    return devices_[index].connected;
}

bool KeyboardDevice::isKeyDown(KeyCode key, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    return devices_[index].visible.keys.test(static_cast<size_t>(key));
}

bool KeyboardDevice::isKeyPressed(KeyCode key, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    size_t k = static_cast<size_t>(key);
    bool cur = devices_[index].visible.keys.test(k);
    bool prev = devices_[index].prevState.keys.test(k);
    return cur && !prev;
}

bool KeyboardDevice::isKeyReleased(KeyCode key, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    size_t k = static_cast<size_t>(key);
    bool cur = devices_[index].visible.keys.test(k);
    bool prev = devices_[index].prevState.keys.test(k);
    return !cur && prev;
}

ModifierFlags KeyboardDevice::modifiers(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return ModifierFlags::None;
    return devices_[index].visible.modifiers;
}

const std::u32string& KeyboardDevice::textInput(DeviceIndex index) const {
    static const std::u32string empty;
    if (index >= kMaxDevices || !devices_[index].connected) return empty;
    return devices_[index].visible.textBuffer;
}

void KeyboardDevice::clearTextInput(DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].buffer.writableRef().textBuffer.clear();
}

Duration KeyboardDevice::keyHoldDuration(KeyCode key, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return Duration{};
    if (gate_.blocked() || devices_[index].held.suppressed(static_cast<uint32_t>(key))) return Duration{};
    auto it = devices_[index].pressStartTimes.find(static_cast<uint16_t>(key));
    if (it != devices_[index].pressStartTimes.end()) {
        return Clock::now() - it->second;
    }
    return Duration{};
}

Observer& KeyboardDevice::observer() { return observer_; }
InputBuffer& KeyboardDevice::inputBuffer() { return inputBuffer_; }

void KeyboardDevice::injectKeyState(KeyCode key, bool down, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    auto& state = devices_[index].buffer.writableRef();
    size_t k = static_cast<size_t>(key);
    bool wasDown = state.keys.test(k);
    state.keys.set(k, down);
    updateModifiers(state);

    auto now = Clock::now();
    uint16_t code = static_cast<uint16_t>(key);

    if (down && !wasDown) {
        devices_[index].pressStartTimes[code] = now;
        emit(index, EventType::Press, code, now);
    } else if (!down && wasDown) {
        devices_[index].pressStartTimes.erase(code);
        emit(index, EventType::Release, code, now);
    }
}

void KeyboardDevice::injectTextInput(char32_t ch, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    if (gate_.blocked()) return;  // EG-IN-1: text (IME commits included) is dropped while blocked
    devices_[index].buffer.writableRef().textBuffer.push_back(ch);
    InputEvent ev{DeviceType::Keyboard, index, EventType::Text, 0, 0.0f, 0, Clock::now()};
    observer_.notify(ev);
}

void KeyboardDevice::setConnected(bool connected, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].connected = connected;
}

void KeyboardDevice::setBlocked(bool blocked) { gate_.request(blocked); }
bool KeyboardDevice::isBlocked() const { return gate_.blocked(); }

void KeyboardDevice::emit(DeviceIndex index, EventType type, uint16_t code, TimePoint when) {
    // EG-IN-1: nothing reaches the buffer or observers while blocked.
    if (gate_.blocked()) return;
    // EG-IN-3: the game never saw this press, so it gets no release either.
    if (type == EventType::Release && devices_[index].held.consumeRelease(code)) return;
    if (type == EventType::Press && devices_[index].held.suppressed(code)) return;
    InputEvent ev{DeviceType::Keyboard, index, type, code,
                  type == EventType::Press ? 1.0f : 0.0f, 0, when};
    inputBuffer_.push(ev);
    observer_.notify(ev);
}

void KeyboardDevice::emitReleasesOf(DeviceIndex index, const State& state) {
    const auto now = Clock::now();
    for (size_t k = 0; k < static_cast<size_t>(KeyCode::MaxKey); ++k) {
        if (!state.keys.test(k)) continue;
        InputEvent ev{DeviceType::Keyboard, index, EventType::Release,
                      static_cast<uint16_t>(k), 0.0f, 0, now};
        inputBuffer_.push(ev);
        observer_.notify(ev);
    }
}

void KeyboardDevice::updateModifiers(State& state) {
    ModifierFlags mods = ModifierFlags::None;
    if (state.keys.test(static_cast<size_t>(KeyCode::LShift)) ||
        state.keys.test(static_cast<size_t>(KeyCode::RShift)))
        mods = mods | ModifierFlags::Shift;
    if (state.keys.test(static_cast<size_t>(KeyCode::LCtrl)) ||
        state.keys.test(static_cast<size_t>(KeyCode::RCtrl)))
        mods = mods | ModifierFlags::Ctrl;
    if (state.keys.test(static_cast<size_t>(KeyCode::LAlt)) ||
        state.keys.test(static_cast<size_t>(KeyCode::RAlt)))
        mods = mods | ModifierFlags::Alt;
    if (state.keys.test(static_cast<size_t>(KeyCode::LSuper)) ||
        state.keys.test(static_cast<size_t>(KeyCode::RSuper)))
        mods = mods | ModifierFlags::Super;
    state.modifiers = mods;
}

} // namespace ergo::input
