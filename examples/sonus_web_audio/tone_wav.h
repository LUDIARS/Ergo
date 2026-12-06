#pragma once
/// A short sine tone written as a 16-bit mono PCM WAV, so the example needs no asset
/// file (ergo_audio's Sonus backend loads sounds from a path; in the browser that path is
/// in Emscripten's in-memory file system).
#include <string>

namespace sonus_web_example {

/// Writes `seconds` of a `frequency` Hz sine at 48 kHz (with 5 ms fades) to `path`.
/// Returns false when the file cannot be written.
bool write_tone_wav(const std::string& path, double frequency, double seconds);

} // namespace sonus_web_example
