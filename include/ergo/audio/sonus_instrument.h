#pragma once

#include "ergo/audio/audio_engine.h"

#include <optional>

namespace ergo::audio::sonus {

/// Use the same absolute sample for a chart target and every voice at that
/// instant. Grid divisions (4 = quarter, 8 = eighth, 12 = triplet eighth)
/// are resolved by Sonus on the transport, including tempo changes.
struct When {
    enum class Kind { Immediate, Sample, Grid };
    Kind kind = Kind::Immediate;
    uint64_t value = 0;
    static When at(uint64_t sample) { return {Kind::Sample, sample}; }
    static When grid(uint32_t division) { return {Kind::Grid, division}; }
};

/// Sonus backend only. Call on the initialize() thread and pump Engine::update()
/// after submitting input. One transport is shared by the game's instruments.
/// `when` places the change on an exact sample (When::at) or, for a running
/// transport, on the next grid line; the default is the next rendered block. A
/// sample that has already been rendered takes effect at the next block instead,
/// so leave Timing::output_latency_s plus one update interval of headroom.
/// With When::at the first beat of bar 0 is that sample (grid is refused here).
bool start_transport(float bpm, uint16_t beats_per_bar = 4, uint16_t beat_unit = 4, When when = {});
bool set_tempo(float bpm, When when = {});
/// Holds the musical position. Grid starts that have not sounded wait and keep
/// their distance in ticks; sounding notes and When::at starts are not affected.
bool pause_transport(When when = {});
/// Continues from the held position (grid is refused: a held grid never comes).
bool resume_transport(When when = {});
/// Zero-based, tick 0..959. Allowed while held, e.g. to run in from an earlier beat.
bool seek_transport(int32_t bar, int32_t beat, int32_t tick = 0, When when = {});
bool stop_transport(); // cancels pending grid starts, does not stop sounding notes

struct Timing {
    uint32_t sample_rate = 0;            ///< 0 when unavailable
    uint64_t clock_sample = 0;           ///< Sonus render clock at the most recent update
    double output_latency_s = 0;         ///< Sonus estimate including render-ahead
    bool musical = false;                ///< transport snapshot available
    int32_t bar = 0, beat = 0, tick = 0; ///< zero-based, 960 ticks/quarter

    /// Relative to this snapshot. Convert a shared audible deadline into this
    /// device's render clock. Too late, unavailable or out of range -> nullopt.
    std::optional<uint64_t> sample_after_ms(double delay_ms) const;
    /// Positive before the target is heard, negative after. The host can
    /// subtract input latency from the input timestamp before judging it.
    std::optional<double> until_ms(uint64_t target_sample) const;
};
Timing timing();

/// Keep one handle per key press, including overlapping strikes of one pitch.
struct NoteHandle {
    uint64_t session = 0, playback = 0;
    explicit operator bool() const { return playback != 0; }
};

/// Use a preloaded WAV or load_sound_pcm(). MIDI key and sample root 0..127,
/// velocity 1..127, linear volume 0..1. Returns {} on rejection, including
/// unsupported transposition. A finite sample ends naturally if not released.
/// Map MIDI velocity zero to note_off on the corresponding handle.
[[nodiscard]] NoteHandle note_on(SoundHandle sample, int root, int key, int velocity,
                                 float volume = 1.0f, When when = {});
bool note_off(NoteHandle note, float fade_seconds = 0.005f, When when = {});
/// Absolute linear playback gain (0..1), including velocity.
bool set_note_gain(NoteHandle note, float gain);

} // namespace ergo::audio::sonus
