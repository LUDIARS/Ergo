#include "ergo/live_review/c_bridge.h"

#include <string_view>

#include "ergo/live_review/bridge.h"

using ergo::live_review::Bridge;
using ergo::live_review::InputCapture;
using ergo::live_review::installed_bridge;
using ergo::live_review::write_json_to_buffer;

namespace {

std::string_view view_of(const char* text) { return text != nullptr ? std::string_view(text) : std::string_view(); }

} // namespace

extern "C" {

uint32_t ergo_lr_pause_acquire(const char* reason) {
    Bridge* b = installed_bridge();
    return b != nullptr ? b->acquire_pause(view_of(reason)) : 0u;
}

void ergo_lr_pause_release(uint32_t token) {
    if (Bridge* b = installed_bridge()) b->release_pause(token);
}

int32_t ergo_lr_is_paused(void) {
    Bridge* b = installed_bridge();
    return b != nullptr && b->is_paused() ? 1 : 0;
}

int32_t ergo_lr_state_json(char* buffer, int32_t capacity) {
    Bridge* b = installed_bridge();
    return b != nullptr ? write_json_to_buffer(b->state_json(), buffer, capacity) : -1;
}

int32_t ergo_lr_jump_targets_json(char* buffer, int32_t capacity) {
    Bridge* b = installed_bridge();
    return b != nullptr ? write_json_to_buffer(b->jump_targets_json(), buffer, capacity) : -1;
}

int32_t ergo_lr_jump(const char* id) {
    Bridge* b = installed_bridge();
    return b != nullptr && b->jump(view_of(id)) ? 1 : 0;
}

int32_t ergo_lr_boundaries_json(float css_x, float css_y, char* buffer, int32_t capacity) {
    Bridge* b = installed_bridge();
    return b != nullptr ? write_json_to_buffer(b->boundaries_json(css_x, css_y), buffer, capacity) : -1;
}

int32_t ergo_lr_scene_json(char* buffer, int32_t capacity) {
    Bridge* b = installed_bridge();
    return b != nullptr ? write_json_to_buffer(b->scene_json(), buffer, capacity) : -1;
}

int32_t ergo_lr_viewport_json(char* buffer, int32_t capacity) {
    Bridge* b = installed_bridge();
    return b != nullptr ? write_json_to_buffer(b->viewport_json(), buffer, capacity) : -1;
}

int32_t ergo_lr_capture_request(void) {
    Bridge* b = installed_bridge();
    return b != nullptr && b->capture_request() ? 1 : 0;
}

int32_t ergo_lr_capture_poll(int32_t* width, int32_t* height) {
    Bridge* b = installed_bridge();
    return b != nullptr ? b->capture_poll(width, height) : -1;
}

int32_t ergo_lr_capture_copy(uint8_t* buffer, int32_t capacity) {
    Bridge* b = installed_bridge();
    return b != nullptr ? b->capture_copy(buffer, capacity) : -1;
}

int32_t ergo_lr_layout_editable(const char* target_id) {
    Bridge* b = installed_bridge();
    return b != nullptr && b->layout_editable(view_of(target_id)) ? 1 : 0;
}

int32_t ergo_lr_layout_apply(const char* target_id, float x, float y, float w, float h, char* buffer,
                             int32_t capacity) {
    Bridge* b = installed_bridge();
    if (b == nullptr) return -1;
    const auto json = b->layout_apply(view_of(target_id), x, y, w, h);
    return json ? write_json_to_buffer(*json, buffer, capacity) : -1;
}

void ergo_lr_layout_revert(const char* target_id) {
    if (Bridge* b = installed_bridge()) b->layout_revert(view_of(target_id));
}

void ergo_lr_set_input_capture(int32_t mode) {
    Bridge* b = installed_bridge();
    if (b == nullptr) return;
    switch (mode) {
    case ERGO_LR_INPUT_CAPTURE_ALL:     b->set_input_capture(InputCapture::All); break;
    case ERGO_LR_INPUT_CAPTURE_POINTER: b->set_input_capture(InputCapture::Pointer); break;
    default:                            b->set_input_capture(InputCapture::None); break;
    }
}

int32_t ergo_lr_input_capture(void) {
    Bridge* b = installed_bridge();
    return b != nullptr ? static_cast<int32_t>(b->input_capture()) : ERGO_LR_INPUT_CAPTURE_NONE;
}

} // extern "C"
