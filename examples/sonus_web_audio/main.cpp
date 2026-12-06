/// sonus_web_audio — ergo_audio's Sonus backend in the browser (Emscripten).
///
/// What a browser game does with ergo_audio (spec/module/audio_sonus.md):
///   1. Engine::initialize() with Output::Platform (= Web Audio in the browser).
///   2. Load sounds as usual (here a generated WAV in Emscripten's memory file system).
///   3. In its own user-gesture handler (click / key / touch), call
///      sonus::resume_web_audio() once the browser allows sound, then play.
///   4. Engine::update() every frame (emscripten_set_main_loop).
/// Serve the page cross-origin isolated (COOP same-origin + COEP require-corp).
#include "tone_wav.h"

#include "ergo/audio/audio_engine.h"
#include "ergo/audio/sonus_options.h"
#include "ergo/audio/sonus_web.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <cstdio>

namespace {

using ergo::audio::Engine;
using ergo::audio::SoundHandle;

SoundHandle g_tone        = ergo::audio::INVALID_SOUND;
bool        g_was_running = false;

/// Every gesture: unlock (harmless once running) and play the tone.
void on_gesture(const char* what) {
    const bool asked = ergo::audio::sonus::resume_web_audio();
    std::printf("[sonus_web_audio] %s: resume_web_audio() = %s\n", what, asked ? "true" : "false");
    Engine::instance().play(g_tone, 0.8f, 1.0f);
}

EM_BOOL on_click(int, const EmscriptenMouseEvent*, void*) {
    on_gesture("click");
    return EM_TRUE;
}
EM_BOOL on_key(int, const EmscriptenKeyboardEvent*, void*) {
    on_gesture("key");
    return EM_FALSE;
}
EM_BOOL on_touch(int, const EmscriptenTouchEvent*, void*) {
    on_gesture("touch");
    return EM_TRUE;
}

void frame() {
    Engine::instance().update();
    const bool running = ergo::audio::sonus::web_audio_running();
    if (running != g_was_running) {
        std::printf("[sonus_web_audio] web_audio_running() = %s\n", running ? "true" : "false");
        g_was_running = running;
    }
}

} // namespace

int main() {
    ergo::audio::sonus::Options opt;
    opt.output = ergo::audio::sonus::Output::Platform;  // Web Audio in the browser
    if (!ergo::audio::sonus::configure(opt) || !Engine::instance().initialize()) {
        std::printf("[sonus_web_audio] ergo_audio failed to start (see the log above)\n");
        return 1;
    }
    const char* path = "/tmp/tone_a4.wav";
    if (!sonus_web_example::write_tone_wav(path, 440.0, 0.4)) {
        std::printf("[sonus_web_audio] could not write %s\n", path);
        return 1;
    }
    g_tone = Engine::instance().load_sound(path);
    if (g_tone == ergo::audio::INVALID_SOUND) return 1;

    emscripten_set_click_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, EM_FALSE, &on_click);
    emscripten_set_keydown_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, EM_FALSE, &on_key);
    emscripten_set_touchend_callback(EMSCRIPTEN_EVENT_TARGET_DOCUMENT, nullptr, EM_FALSE, &on_touch);
    std::printf("[sonus_web_audio] ready: click, press a key or tap to unlock audio and play a tone\n");

    emscripten_set_main_loop(&frame, 0, EM_FALSE);
    return 0;
}
