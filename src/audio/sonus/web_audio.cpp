/// ergo::audio::sonus::resume_web_audio() / web_audio_running(): the browser unlock of
/// the Sonus backend (include/ergo/audio/sonus_web.h). A thin forward to Sonus'
/// snd::platform::ResumeWebAudio() / WebAudioRunning() (Sonus CONTRACTS.md D-220), which
/// are no-ops returning false outside Emscripten. ERGO_AUDIO_SONUS_WEB_AUDIO is set by
/// CMake only when the Sonus checkout has that header; an older Sonus has no Web output,
/// so both functions then return false here.
#include "ergo/audio/sonus_web.h"

#if defined(ERGO_AUDIO_SONUS_WEB_AUDIO)
#include "snd/platform/web_audio.hpp"
#endif

namespace ergo::audio::sonus {

bool resume_web_audio() {
#if defined(ERGO_AUDIO_SONUS_WEB_AUDIO)
    return snd::platform::ResumeWebAudio();
#else
    return false;
#endif
}

bool web_audio_running() {
#if defined(ERGO_AUDIO_SONUS_WEB_AUDIO)
    return snd::platform::WebAudioRunning();
#else
    return false;
#endif
}

} // namespace ergo::audio::sonus
