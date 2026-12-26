#include "instrument.h"

#include "ergo/audio/sonus_instrument.h"

#include <cmath>
#include <limits>

namespace ergo::audio::sonus {
namespace {

using sonus_detail::InstrumentState;
using sonus_detail::owner_instrument;

bool valid_gain(float gain) { return gain >= 0 && gain <= 1; }
bool valid_tempo(float bpm) { return bpm > 0 && bpm < 10000; } // Sonus music/transport_update
bool valid_key(int key) { return key >= 0 && key <= 127; }
bool valid_transport(const InstrumentState* state) { return state && state->transport.value; }
bool valid_note(const InstrumentState* state, NoteHandle note) {
    return state && state->session == note.session && state->buffers->playing(note.playback);
}

bool schedule(const InstrumentState& state, When when, snd_when& out) {
    switch (when.kind) {
        case When::Kind::Immediate: return true;
        case When::Kind::Sample:
            out.kind = SND_WHEN_CLOCK_SAMPLE;
            out.value = when.value;
            return true;
        case When::Kind::Grid:
            // Sonus falls back to immediate on an absent transport. Refuse instead.
            if (!state.transport.value || !when.value || when.value > 4 * SND_TICKS_PER_BEAT)
                return false;
            out.kind = SND_WHEN_GRID;
            out.count = static_cast<uint32_t>(when.value);
            out.transport = state.transport;
            return true;
    }
    return false;
}

} // namespace

bool start_transport(float bpm, uint16_t beats_per_bar, uint16_t beat_unit, When when) {
    auto* state = owner_instrument();
    snd_when request{};
    if (!state || state->transport.value || !valid_tempo(bpm) || !beats_per_bar ||
        (beat_unit != 2 && beat_unit != 4 && beat_unit != 8 && beat_unit != 16) ||
        !schedule(*state, when, request))
        return false;
    const bool now = when.kind == When::Kind::Immediate;
    const snd_transport_desc desc{bpm, beats_per_bar, beat_unit, now ? 1u : 0u, 0};
    const auto transport = snd_create_transport(state->sys, &desc);
    if (!transport.value) return false;
    if (!now && snd_set_transport_state(state->sys, transport, SND_TRANSPORT_PLAYING, &request) !=
                    SND_OK) {
        snd_destroy_transport(state->sys, transport);
        return false;
    }
    state->transport = transport;
    return true;
}

bool set_tempo(float bpm, When when) {
    auto* state = owner_instrument();
    snd_when request{};
    return valid_transport(state) && valid_tempo(bpm) && schedule(*state, when, request) &&
           snd_set_tempo(state->sys, state->transport, bpm, &request) == SND_OK;
}

bool pause_transport(When when) {
    auto* state = owner_instrument();
    snd_when request{};
    return valid_transport(state) && schedule(*state, when, request) &&
           snd_set_transport_state(state->sys, state->transport, SND_TRANSPORT_PAUSED, &request) ==
               SND_OK;
}

bool resume_transport(When when) {
    auto* state = owner_instrument();
    snd_when request{};
    return valid_transport(state) && when.kind != When::Kind::Grid &&
           schedule(*state, when, request) &&
           snd_set_transport_state(state->sys, state->transport, SND_TRANSPORT_PLAYING, &request) ==
               SND_OK;
}

bool seek_transport(int32_t bar, int32_t beat, int32_t tick, When when) {
    auto* state = owner_instrument();
    snd_when request{};
    if (!valid_transport(state) || bar < 0 || beat < 0 || tick < 0 || tick >= static_cast<int32_t>(SND_TICKS_PER_BEAT) ||
        !schedule(*state, when, request))
        return false;
    const snd_musical_time position{bar, beat, tick};
    return snd_seek_transport(state->sys, state->transport, &position, &request) == SND_OK;
}

bool stop_transport() {
    auto* state = owner_instrument();
    if (!state || !state->transport.value ||
        snd_destroy_transport(state->sys, state->transport) != SND_OK)
        return false;
    state->transport = {};
    return true;
}

Timing timing() {
    auto* state = owner_instrument();
    snd_stats stats{};
    if (!state || snd_get_stats(state->sys, &stats) != SND_OK) return {};
    Timing t{state->sample_rate, stats.clock_sample, stats.output_latency_s};
    snd_position pos{};
    if (state->transport.value &&
        snd_get_transport_position(state->sys, state->transport, &pos) == SND_OK) {
        t.musical = true;
        t.bar = pos.musical.bar;
        t.beat = pos.musical.beat;
        t.tick = pos.musical.tick;
    }
    return t;
}

std::optional<uint64_t> Timing::sample_after_ms(double delay_ms) const {
    const double frames = std::round((delay_ms / 1000.0 - output_latency_s) * sample_rate);
    if (!sample_rate || !(frames >= 0 && frames < 0x1p64)) return std::nullopt;
    const auto offset = static_cast<uint64_t>(frames);
    if (offset > std::numeric_limits<uint64_t>::max() - clock_sample) return std::nullopt;
    return clock_sample + offset;
}

std::optional<double> Timing::until_ms(uint64_t target_sample) const {
    if (!sample_rate || !std::isfinite(output_latency_s)) return std::nullopt;
    const double frames = target_sample >= clock_sample
                              ? static_cast<double>(target_sample - clock_sample)
                              : -static_cast<double>(clock_sample - target_sample);
    return 1000.0 * (frames / sample_rate + output_latency_s);
}

NoteHandle note_on(SoundHandle sample, int root, int key, int velocity, float volume, When when) {
    auto* state = owner_instrument();
    snd_when request{};
    if (!state || !valid_key(root) || !valid_key(key) || velocity < 1 || velocity > 127 ||
        !valid_gain(volume) || !schedule(*state, when, request))
        return {};
    const float pitch = std::exp2(static_cast<float>(key - root) / 12.0f);
    const float gain = volume * (static_cast<float>(velocity) / 127.0f);
    const uint64_t playback = state->buffers->play_note(sample, gain, pitch, request);
    return playback ? NoteHandle{state->session, playback} : NoteHandle{};
}

bool note_off(NoteHandle note, float fade_seconds, When when) {
    auto* state = owner_instrument();
    snd_when request{};
    if (!valid_note(state, note) || !std::isfinite(fade_seconds) || fade_seconds < 0 ||
        !schedule(*state, when, request))
        return false;
    return snd_stop(state->sys, snd_playback_handle{note.playback}, fade_seconds, &request) ==
           SND_OK;
}

bool set_note_gain(NoteHandle note, float gain) {
    auto* state = owner_instrument();
    return valid_note(state, note) && valid_gain(gain) &&
           snd_set_playback_volume(state->sys, snd_playback_handle{note.playback}, gain) == SND_OK;
}

} // namespace ergo::audio::sonus
