#ifndef ERGO_LIVE_REVIEW_C_BRIDGE_H
#define ERGO_LIVE_REVIEW_C_BRIDGE_H
/* The C bridge for Web (Emscripten) hosts (spec/feature/module/live_review.md §5.4).
 *
 * The browser library's host adapter (createErgoWasmHost) calls these. They act on the Bridge installed with
 * ergo::live_review::install_bridge(); with none installed, functions return 0 / -1.
 *
 * JSON functions write into the caller's buffer: the return value is the JSON length in bytes without the
 * NUL. When length + 1 > capacity, an empty string is written (capacity > 0) and the caller retries with
 * length + 1 bytes. The bridge never allocates memory the caller must free.
 *
 * Coordinates are CSS px with the canvas top-left as origin.
 * Emscripten link settings: EXPORTED_FUNCTIONS += _malloc, _free; EXPORTED_RUNTIME_METHODS += HEAPU8.
 * With -pthread the heap is a SharedArrayBuffer: copy with HEAPU8.slice before ImageData / TextDecoder.
 */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ERGO_LR_INPUT_CAPTURE_NONE    0
#define ERGO_LR_INPUT_CAPTURE_POINTER 1
#define ERGO_LR_INPUT_CAPTURE_ALL     2

/* Pause requests. acquire returns 0 when the app cannot pause. release only frees bridge-issued tokens. */
uint32_t ergo_lr_pause_acquire(const char* reason);
void     ergo_lr_pause_release(uint32_t token);
int32_t  ergo_lr_is_paused(void);

/* {"installed","paused","pauseCount","canPause","inputCapture","inputGate","capture","layout","jump"} */
int32_t ergo_lr_state_json(char* buffer, int32_t capacity);
/* [{"id","label","layoutId"}] */
int32_t ergo_lr_jump_targets_json(char* buffer, int32_t capacity);
int32_t ergo_lr_jump(const char* id);
/* [{"kind","id","path","label","rect":[x,y,w,h],"attrs":{},"editable"}] innermost first */
int32_t ergo_lr_boundaries_json(float css_x, float css_y, char* buffer, int32_t capacity);
/* {"layoutId","frameId","name"} */
int32_t ergo_lr_scene_json(char* buffer, int32_t capacity);
/* {"x","y","width","height","scale"} the design viewport in CSS px */
int32_t ergo_lr_viewport_json(char* buffer, int32_t capacity);

/* Capture of the frame without the overlay: request, poll until 1, then copy (RGBA8, top-down). */
int32_t ergo_lr_capture_request(void);
int32_t ergo_lr_capture_poll(int32_t* width, int32_t* height);
int32_t ergo_lr_capture_copy(uint8_t* buffer, int32_t capacity);

/* Layout (§17): editable / apply (CSS rect in, {"unit","x","y","w","h"} out, -1 = refused) / revert. */
int32_t ergo_lr_layout_editable(const char* target_id);
int32_t ergo_lr_layout_apply(const char* target_id, float x, float y, float w, float h,
                             char* buffer, int32_t capacity);
void    ergo_lr_layout_revert(const char* target_id);

/* Input capture: ALL for the whole of redline mode (every game input stops), NONE after it, POINTER while
 * the pointer is over the toolbar. */
void    ergo_lr_set_input_capture(int32_t mode);
int32_t ergo_lr_input_capture(void);

#ifdef __cplusplus
}
#endif

#endif /* ERGO_LIVE_REVIEW_C_BRIDGE_H */
