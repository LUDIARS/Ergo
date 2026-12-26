#pragma once

#include "sound_buffers.h"

namespace ergo::audio::sonus_detail {

/// Published and withdrawn alongside the engine. Only its owner can borrow
/// this state or run shutdown(), so the pointers remain valid during a call.
struct InstrumentState {
    snd_system* sys = nullptr;
    SoundBuffers* buffers = nullptr;
    uint32_t sample_rate = 0;
    uint64_t session = 0;
    snd_transport_handle transport{};
};
InstrumentState* owner_instrument();

} // namespace ergo::audio::sonus_detail
