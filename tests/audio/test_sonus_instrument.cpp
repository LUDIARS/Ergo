// Inspect actual Sonus output, without a host device, wall-clock sleeps for
// note scheduling, recorded assets, or a second quantizer.
#include "ergo/audio/sonus_instrument.h"
#include "ergo/audio/sonus_manual.h"
#include "ergo/audio/sonus_options.h"

#include "gtest/gtest.h"

#include <chrono>
#include <cmath>
#include <limits>
#include <thread>
#include <vector>

namespace {
using namespace ergo::audio;
using namespace ergo::audio::sonus;

struct Capture {
    ManualDevice device{};
    std::vector<float> pcm;

    ~Capture() { shutdown(); }

    bool start(uint32_t frames = 128) {
        shutdown();
        Options o;
        o.output = Output::Manual;
        o.block_frames = frames;
        if (!configure(o) || !initialize()) return false;
        device = manual_device();
        pcm.clear();
        return device.channels == 2 && device.period_frames == frames &&
               device.sample_rate == 48000 && settle();
    }

    // Wait for a known full render queue before placing input. The audio
    // thread refills asynchronously, even with the manual output device.
    bool settle() const {
        const auto expected = pcm.size() / 2 + device.render_ahead_frames;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        do {
            update();
            if (timing().clock_sample == expected) return true;
            std::this_thread::sleep_for(std::chrono::microseconds(50));
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    }

    bool render(uint32_t periods) {
        const auto before = pcm.size();
        const auto frames = periods * device.period_frames;
        pcm.resize(before + frames * 2);
        update();
        return advance_output(periods, pcm.data() + before, frames) && settle();
    }

    size_t onset() const {
        for (size_t i = 0; i < pcm.size() / 2; ++i)
            if (std::abs(pcm[2 * i]) > 1e-5f) return i;
        return pcm.size() / 2;
    }
};

SoundHandle level() {
    const std::vector<float> mono(48000, 0.25f);
    return load_sound_pcm(mono.data(), mono.size(), 48000);
}

TEST(SonusInstrument, ImmediateVelocityGainAndIndependentRelease) {
    Capture c;
    ASSERT_TRUE(c.start());
    const auto h = level();
    const auto a = note_on(h, 69, 69, 127, 0.5f);
    const auto b = note_on(h, 69, 69, 64);
    ASSERT_TRUE(a && b);
    ASSERT_TRUE(c.render(12));
    EXPECT_EQ(c.onset(), c.device.render_ahead_frames);
    EXPECT_EQ(stats().sounds_held, 1u);
    const float both = c.pcm.back();
    EXPECT_GT(both, 0.01f);
    ASSERT_TRUE(note_off(a, 0));
    ASSERT_TRUE(c.render(12));
    EXPECT_EQ(stats().plays_active, 1u);
    EXPECT_FALSE(note_off(a));
    const float single = c.pcm.back();
    EXPECT_NEAR(single / both, 64.0 / (63.5 + 64.0), 0.001);
    ASSERT_TRUE(set_note_gain(b, 0.25f));
    ASSERT_TRUE(c.render(12));
    EXPECT_NEAR(c.pcm.back() / single, 0.25 * 127 / 64, 0.001);
    ASSERT_TRUE(note_off(b));
    ASSERT_TRUE(c.render(16));
    EXPECT_EQ(stats().plays_active, 0u);
    EXPECT_FLOAT_EQ(c.pcm.back(), 0.0f);
}

TEST(SonusInstrument, ClockScheduledPitchStopAndEarlyRelease) {
    Capture c;
    ASSERT_TRUE(c.start());
    std::vector<float> mono(48000);
    for (size_t i = 0; i < mono.size(); ++i)
        mono[i] = static_cast<float>(0.25 * std::cos(6.283185307179586 * 440.0 * i / 48000));
    const auto h = load_sound_pcm(mono.data(), mono.size(), 48000);
    const auto start = timing().clock_sample + 1777;
    const auto a = note_on(h, 69, 81, 110, 1, When::at(start));
    const auto b = note_on(h, 69, 69, 127, 1, When::at(start - 500));
    ASSERT_TRUE(a && b);
    ASSERT_TRUE(note_off(b, 0));
    ASSERT_TRUE(note_off(a, 0, When::at(start + 6000)));
    ASSERT_TRUE(c.render(80));
    EXPECT_NEAR(c.onset(), start, 1);
    int rises = 0;
    for (size_t i = start + 200; i < start + 5000; ++i)
        if (c.pcm[2 * (i - 1)] <= 0 && c.pcm[2 * i] > 0) ++rises;
    EXPECT_EQ(rises, 88); // 0.1 s of 880 Hz
    EXPECT_GT(std::abs(c.pcm[2 * (start + 5400)]), 0.01f);
    EXPECT_FLOAT_EQ(c.pcm.back(), 0.0f);
    EXPECT_EQ(stats().plays_active, 0u);
}

TEST(SonusInstrument, GridFollowsTempoAndTransportLifetime) {
    Capture c;
    ASSERT_TRUE(c.start());
    const auto h = level();
    const auto origin = timing().clock_sample;
    ASSERT_TRUE(start_transport(120));
    ASSERT_TRUE(c.render(5));
    EXPECT_TRUE(timing().musical);
    EXPECT_EQ(timing().beat, 0);
    EXPECT_NEAR(timing().tick, 25.6, 1);
    const auto note = note_on(h, 69, 69, 127, 1, When::grid(16));
    ASSERT_TRUE(note);
    ASSERT_TRUE(c.render(5));
    const auto change = timing().clock_sample;
    ASSERT_TRUE(set_tempo(60));
    ASSERT_TRUE(c.render(100));
    // First sixteenth at 120 BPM would be 6000 samples. At the tempo
    // change only the remaining distance doubles.
    EXPECT_NEAR(c.onset(), change + 2 * (6000 - (change - origin)), 1);
    ASSERT_TRUE(note_off(note, 0));
    ASSERT_TRUE(c.render(8));
    ASSERT_TRUE(note_on(h, 69, 69, 127, 1, When::grid(4)));
    ASSERT_TRUE(c.render(4));
    ASSERT_TRUE(stop_transport());
    EXPECT_FALSE(note_on(h, 69, 69, 127, 1, When::grid(4)));
    ASSERT_TRUE(c.render(8));
    EXPECT_EQ(stats().plays_active, 0u);
    EXPECT_FALSE(timing().musical);
}

// The transport's first beat, a tempo change, a hold and a seek all land on the sample they
// were given, so a chart and the quantizer can share one time line.
TEST(SonusInstrument, TransportChangesLandOnTheirSample) {
    Capture c;
    ASSERT_TRUE(c.start());
    const auto h = level();
    EXPECT_FALSE(start_transport(120, 4, 4, When::grid(4)));
    const auto first_beat = timing().clock_sample + 5001;
    ASSERT_TRUE(start_transport(120, 4, 4, When::at(first_beat)));
    // The next quarter line after the start: 24000 samples at 120 BPM. At 6000 samples in
    // (a quarter of the beat) the tempo halves, so the other 18000 take 36000.
    ASSERT_TRUE(c.render(45));
    ASSERT_TRUE(timing().clock_sample > first_beat);
    ASSERT_TRUE(note_on(h, 69, 69, 127, 1, When::grid(4)));
    ASSERT_TRUE(set_tempo(60, When::at(first_beat + 6000)));
    ASSERT_TRUE(c.render(380));
    EXPECT_NEAR(static_cast<double>(c.onset()), static_cast<double>(first_beat + 6000 + 36000), 1);
}

TEST(SonusInstrument, HeldGridNoteSoundsAfterResumeAtTheRemainingDistance) {
    Capture c;
    ASSERT_TRUE(c.start());
    const auto h = level();
    const auto first_beat = timing().clock_sample + 3000;
    ASSERT_TRUE(start_transport(120, 4, 4, When::at(first_beat)));
    ASSERT_TRUE(c.render(40));
    ASSERT_TRUE(note_on(h, 69, 69, 127, 1, When::grid(4)));
    ASSERT_TRUE(pause_transport(When::at(first_beat + 9000)));
    ASSERT_TRUE(c.render(300)); // past where the beat would have been
    EXPECT_EQ(c.onset(), c.pcm.size() / 2);
    EXPECT_TRUE(timing().musical);
    EXPECT_NEAR(timing().tick, 360, 1); // 9000 of 24000 samples
    EXPECT_FALSE(resume_transport(When::grid(4)));
    const auto again = timing().clock_sample + 4000;
    ASSERT_TRUE(resume_transport(When::at(again)));
    ASSERT_TRUE(c.render(200));
    EXPECT_NEAR(static_cast<double>(c.onset()), static_cast<double>(again + 15000), 1);
}

TEST(SonusInstrument, SeekWhileHeldRunsInFromAnEarlierBeat) {
    Capture c;
    ASSERT_TRUE(c.start());
    const auto h = level();
    EXPECT_FALSE(pause_transport());
    EXPECT_FALSE(resume_transport());
    EXPECT_FALSE(seek_transport(0, 0));
    ASSERT_TRUE(start_transport(120, 3));
    ASSERT_TRUE(c.render(700)); // 89600 samples: bar 1, beat 0 and a bit
    EXPECT_EQ(timing().bar, 1);
    ASSERT_TRUE(pause_transport());
    ASSERT_TRUE(c.render(8));
    EXPECT_FALSE(seek_transport(0, 0, 960));
    EXPECT_FALSE(seek_transport(-1, 0));
    ASSERT_TRUE(seek_transport(0, 2));
    ASSERT_TRUE(c.render(8));
    EXPECT_EQ(timing().bar, 0);
    EXPECT_EQ(timing().beat, 2);
    EXPECT_EQ(timing().tick, 0);
    const auto again = timing().clock_sample + 3000;
    ASSERT_TRUE(resume_transport(When::at(again)));
    ASSERT_TRUE(c.render(40));
    ASSERT_TRUE(note_on(h, 69, 69, 127, 1, When::grid(4)));
    ASSERT_TRUE(c.render(200));
    EXPECT_NEAR(static_cast<double>(c.onset()), static_cast<double>(again + 24000), 1);
    EXPECT_EQ(timing().bar, 1);
}

TEST(SonusInstrument, AudibleDeadlineIsSharedAcrossDifferentDevices) {
    const Timing a{48000, 100000, 0.008}, b{44100, 987654, 0.020};
    const auto first = a.sample_after_ms(500);
    const auto second = b.sample_after_ms(500);
    ASSERT_TRUE(first && second);
    EXPECT_EQ(*first, 123616u);
    EXPECT_EQ(*second, 1008822u);
    EXPECT_NEAR(*a.until_ms(*first), 500.0, 0.001);
    EXPECT_NEAR(*b.until_ms(*second), 500.0, 0.001);
    EXPECT_NEAR(*a.until_ms(99040), -12.0, 0.001);
    EXPECT_FALSE(a.sample_after_ms(2));
    EXPECT_FALSE(a.sample_after_ms(std::numeric_limits<double>::infinity()));
    EXPECT_FALSE(a.sample_after_ms(std::numeric_limits<double>::quiet_NaN()));
    EXPECT_FALSE(Timing{}.until_ms(0));
    const Timing last{48000, UINT64_MAX, 0};
    EXPECT_FALSE(last.sample_after_ms(1));
}

TEST(SonusInstrument, RejectsBadDataWrongThreadAndPreviousSession) {
    Capture c;
    Options o;
    o.block_frames = 96;
    EXPECT_FALSE(configure(o));
    ASSERT_TRUE(c.start(64));
    const auto h = level();
    EXPECT_FALSE(start_transport(0));
    EXPECT_FALSE(set_tempo(120));
    EXPECT_FALSE(note_on(h, 0, 127, 80));
    EXPECT_FALSE(note_on(h, 60, -1, 127));
    EXPECT_FALSE(note_on(h, 60, 60, 0));
    EXPECT_FALSE(note_on(h, 60, 60, 128));
    EXPECT_FALSE(note_on(h, 60, 60, 100, std::numeric_limits<float>::quiet_NaN()));
    EXPECT_FALSE(note_on(h, 60, 60, 100, 1, When::grid(4)));
    ASSERT_TRUE(start_transport(120));
    EXPECT_FALSE(start_transport(120));
    EXPECT_FALSE(set_tempo(10000));
    EXPECT_FALSE(note_on(h, 60, 60, 100, 1, When::grid(0)));
    const auto old = note_on(h, 69, 69, 127);
    ASSERT_TRUE(old);
    bool rejected = false;
    std::thread other([&] {
        rejected = !note_on(h, 69, 69, 100) && !note_off(old) && !stop_transport() &&
                   !timing().sample_rate;
    });
    other.join();
    EXPECT_TRUE(rejected);
    ASSERT_TRUE(c.start(64));
    const auto fresh = note_on(level(), 69, 69, 127);
    ASSERT_TRUE(fresh);
    EXPECT_FALSE(note_off(old));
    EXPECT_FALSE(set_note_gain(old, 0.1f));
    ASSERT_TRUE(c.render(12));
    EXPECT_GT(c.pcm.back(), 0.01f);
    EXPECT_EQ(c.onset(), c.device.render_ahead_frames);
    EXPECT_TRUE(note_off(fresh));
}
} // namespace
