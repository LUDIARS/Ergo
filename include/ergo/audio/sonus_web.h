#pragma once

/// ergo::audio::sonus — the browser (Emscripten) side of ergo_audio's **Sonus** backend.
///
/// In an Emscripten build, `Output::Platform` is the browser's Web Audio (an
/// AudioWorkletNode on the page's AudioContext, Sonus CONTRACTS.md D-220). Browsers keep
/// that context suspended until the person interacts with the page (autoplay policy), so
/// the game calls resume_web_audio() from its own input handling: inside the handler of a
/// pointer down / up, key down or touch end event, on the browser main thread. Ergo never
/// installs page event handlers itself.
///
/// Everywhere else (native builds, or a Sonus without the Web Audio output) both functions
/// do nothing and return false, so callers need no `#if` beyond
/// `#if defined(ERGO_AUDIO_BACKEND_SONUS)` (they exist only in the Sonus build).
/// See spec/module/audio_sonus.md ("ブラウザ (Emscripten)").

namespace ergo::audio::sonus {

/// Ask the Web Audio context of the running engine to start. Call it from a user-gesture
/// handler, after Engine::initialize() (Output::Platform). Returns true when the context
/// runs or was asked to run. Before initialize(), with another output, or outside the
/// browser: false (no log; calling it on every gesture is fine).
bool resume_web_audio();

/// True when the Web Audio context runs (the page was unlocked and sound is audible).
bool web_audio_running();

} // namespace ergo::audio::sonus
