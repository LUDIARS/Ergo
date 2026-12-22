#include "ergo/input/usb_device.h"

#include <utility>

namespace ergo::input {

const std::vector<uint8_t> UsbDevice::emptyReport_;

UsbDevice::UsbDevice() = default;
UsbDevice::~UsbDevice() = default;

void UsbDevice::initialize() { initialized_ = true; }
void UsbDevice::shutdown() { initialized_ = false; }

void UsbDevice::poll() {
    // Platform-specific HID polling would go here.
}

void UsbDevice::swapBuffers() {
    const auto transition = gate_.commit();
    const bool blocked = gate_.blocked();
    for (DeviceIndex i = 0; i < kMaxDevices; ++i) {
        if (!devices_[i].connected) continue;
        auto& dev = devices_[i];
        dev.buffer.swap();
        const State& raw = dev.buffer.read();

        if (transition == BlockGate::Transition::Enter) {
            // EG-IN-2: what the game saw held is released exactly once.
            emitReleasesOf(i, dev.visible);
            dev.held.clear();
        } else if (transition == BlockGate::Transition::Exit) {
            // EG-IN-3: buttons still held stay up until released once.
            std::vector<uint32_t> heldCodes;
            for (const auto& [button, down] : raw.buttons) {
                if (down) heldCodes.push_back(button);
            }
            dev.held.capture(std::move(heldCodes));
        } else {
            dev.held.retain([&raw](uint32_t b) {
                auto it = raw.buttons.find(b);
                return it != raw.buttons.end() && it->second;
            });
        }

        if (blocked) {
            dev.visible = State{};  // EG-IN-1: neutral
        } else {
            dev.visible = raw;
            for (auto& [button, down] : dev.visible.buttons) {
                if (down && dev.held.suppressed(button)) down = false;
            }
        }
    }
}

bool UsbDevice::isConnected(DeviceIndex index) const {
    if (index >= kMaxDevices) return false;
    return devices_[index].connected;
}

const std::vector<uint8_t>& UsbDevice::rawReport(DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return emptyReport_;
    return devices_[index].visible.rawReport;
}

float UsbDevice::axisValue(uint32_t axis, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return 0.0f;
    auto& axes = devices_[index].visible.axes;
    auto it = axes.find(axis);
    return it != axes.end() ? it->second : 0.0f;
}

bool UsbDevice::buttonState(uint32_t button, DeviceIndex index) const {
    if (index >= kMaxDevices || !devices_[index].connected) return false;
    auto& buttons = devices_[index].visible.buttons;
    auto it = buttons.find(button);
    return it != buttons.end() ? it->second : false;
}

const HidDescriptor& UsbDevice::descriptor(DeviceIndex index) const {
    static const HidDescriptor empty{};
    if (index >= kMaxDevices || !devices_[index].connected) return empty;
    return devices_[index].descriptor;
}

Observer& UsbDevice::observer() { return observer_; }
InputBuffer& UsbDevice::inputBuffer() { return inputBuffer_; }

void UsbDevice::injectRawReport(const std::vector<uint8_t>& report, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].buffer.writableRef().rawReport = report;
}

void UsbDevice::injectDescriptor(const HidDescriptor& desc, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].descriptor = desc;
}

void UsbDevice::injectAxis(uint32_t axis, float value, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].buffer.writableRef().axes[axis] = value;
    if (gate_.blocked()) return;  // EG-IN-1
    InputEvent ev{DeviceType::UsbGeneric, index, EventType::Axis,
                  static_cast<uint16_t>(axis), value, 0, Clock::now()};
    observer_.notify(ev);
}

void UsbDevice::injectButton(uint32_t button, bool state, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].buffer.writableRef().buttons[button] = state;
    if (gate_.blocked()) return;  // EG-IN-1
    // EG-IN-3: a button held across the block end gets neither press nor release.
    if (!state && devices_[index].held.consumeRelease(button)) return;
    if (state && devices_[index].held.suppressed(button)) return;
    InputEvent ev{DeviceType::UsbGeneric, index,
                  state ? EventType::Press : EventType::Release,
                  static_cast<uint16_t>(button), state ? 1.0f : 0.0f, 0, Clock::now()};
    inputBuffer_.push(ev);
    observer_.notify(ev);
}

void UsbDevice::setConnected(bool connected, DeviceIndex index) {
    if (index >= kMaxDevices) return;
    devices_[index].connected = connected;
}

void UsbDevice::setBlocked(bool blocked) { gate_.request(blocked); }
bool UsbDevice::isBlocked() const { return gate_.blocked(); }

void UsbDevice::emitReleasesOf(DeviceIndex index, const State& state) {
    for (const auto& [button, down] : state.buttons) {
        if (!down) continue;
        InputEvent ev{DeviceType::UsbGeneric, index, EventType::Release,
                      static_cast<uint16_t>(button), 0.0f, 0, Clock::now()};
        inputBuffer_.push(ev);
        observer_.notify(ev);
    }
}

} // namespace ergo::input
