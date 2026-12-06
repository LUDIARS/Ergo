// ergo_audio's Sonus backend (spec/module/audio_sonus.md). Hermetic: the WAV
// files are generated here into a private temp directory, the output is Sonus'
// manual device (no sound card; the test advances it), and the live link listens
// on a loopback port picked per process.
#include "gtest/gtest.h"

#include "ergo/audio/audio_engine.h"
#include "ergo/audio/sonus_manual.h"
#include "ergo/audio/sonus_options.h"
#include "ergo/audio/sonus_web.h"
#include "sonus/log_text.h"
#include "wav_pcm.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#if defined(_WIN32)
#include <process.h>
#define ERGO_TEST_GETPID _getpid
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define ERGO_TEST_GETPID getpid
#endif

// CMake passes the absolute fixture directory; the default is the path from the source root.
#if !defined(ERGO_AUDIO_TEST_FIXTURES)
#define ERGO_AUDIO_TEST_FIXTURES "tests/audio/fixtures"
#endif

using namespace ergo::audio;
namespace fs = std::filesystem;

namespace {

// ---- WAV writing (the test's own fixtures) ---------------------------------------------
void put16(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>(v));
    b.push_back(static_cast<uint8_t>(v >> 8));
}
void put32(std::vector<uint8_t>& b, uint32_t v) {
    put16(b, v & 0xFFFFu);
    put16(b, v >> 16);
}

/// A RIFF WAVE with `format` (1 PCM, 3 float, 0xFFFE extensible over `sub`) and raw sample bytes.
std::vector<uint8_t> wav_bytes(uint16_t format, uint16_t channels, uint32_t rate, uint16_t bits,
                               const std::vector<uint8_t>& data, uint16_t sub = 1) {
    std::vector<uint8_t> fmt;
    put16(fmt, format);
    put16(fmt, channels);
    put32(fmt, rate);
    put32(fmt, rate * channels * (bits / 8u));
    put16(fmt, static_cast<uint16_t>(channels * (bits / 8u)));
    put16(fmt, bits);
    if (format == 0xFFFE) {
        put16(fmt, 22);
        put16(fmt, bits);
        put32(fmt, 0);
        put16(fmt, sub);   // sub-format GUID: tag first, then the fixed KSDATAFORMAT tail
        const uint8_t tail[14] = {0x00, 0x00, 0x00, 0x00, 0x10, 0x00, 0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71};
        fmt.insert(fmt.end(), tail, tail + 14);
    }
    std::vector<uint8_t> b = {'R', 'I', 'F', 'F'};
    put32(b, static_cast<uint32_t>(4 + 8 + fmt.size() + 8 + data.size()));
    b.insert(b.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    put32(b, static_cast<uint32_t>(fmt.size()));
    b.insert(b.end(), fmt.begin(), fmt.end());
    b.insert(b.end(), {'d', 'a', 't', 'a'});
    put32(b, static_cast<uint32_t>(data.size()));
    b.insert(b.end(), data.begin(), data.end());
    return b;
}

/// Mono float32 WAV holding `frames` samples of `value` (a DC level: its peak is exact).
std::vector<uint8_t> dc_wav(float value, uint32_t frames, uint32_t rate = 48000) {
    std::vector<uint8_t> data;
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    for (uint32_t i = 0; i < frames; ++i) put32(data, bits);
    return wav_bytes(3, 1, rate, 32, data);
}

class TempDir {
public:
    TempDir() {
        static int n = 0;
        std::error_code ec;
        dir_ = fs::temp_directory_path(ec) /
               ("ergo-audio-sonus-" + std::to_string(ERGO_TEST_GETPID()) + "-" + std::to_string(++n));
        fs::remove_all(dir_, ec);
        fs::create_directories(dir_, ec);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
    std::string write(const std::string& name, const std::vector<uint8_t>& bytes) const {
        const fs::path p = dir_ / name;
        std::ofstream f(p, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return p.string();
    }

private:
    fs::path dir_;
};

/// Sonus' manual output: the test plays the device itself (advance_output), so a
/// play's length is exact in blocks and no time passes in between.
sonus::Options manual_options() {
    sonus::Options o;
    o.output = sonus::Output::Manual;
    return o;
}

/// One game frame: update(), then one device period.
void frame() {
    Engine::instance().update();
    sonus::advance_output(1);
}

/// frame() until pred() (at most `frames`).
template <class Pred>
bool run_until(Pred pred, int frames = 20000) {
    for (int i = 0; i < frames; ++i) {
        frame();
        if (pred()) return true;
    }
    return false;
}

/// Plays `h` and returns the largest output sample until the play ends, or -1 when the
/// play did not start or did not end. `periods`: device periods it lasted.
float play_and_measure(SoundHandle h, float volume, float pitch, int* periods = nullptr) {
    run_until([] { return sonus::stats().plays_active == 0; });
    sonus::reset_output_peak();
    Engine::instance().play(h, volume, pitch);
    Engine::instance().update();   // starts the queued play
    if (sonus::stats().plays_active != 1u) return -1.0f;
    int n = 0;
    if (!run_until([&] { ++n; return sonus::stats().plays_active == 0; })) return -1.0f;
    if (periods) *periods = n;
    return sonus::stats().output_peak;
}

/// The engine up with `o` (configure + initialize).
bool start(const sonus::Options& o = manual_options()) {
    Engine::instance().shutdown();
    return sonus::configure(o) && Engine::instance().initialize();
}

} // namespace

// ---- WAV decoding --------------------------------------------------------------------
TEST(SonusWav, DecodesPcmAndFloatFormats) {
    // 16-bit stereo: L = 0x4000 (0.5), R = 0xC000 (-0.5), two frames.
    const std::vector<uint8_t> d16 = {0x00, 0x40, 0x00, 0xC0, 0x00, 0x40, 0x00, 0xC0};
    auto w = wav_bytes(1, 2, 44100, 16, d16);
    auto r = detail::decode_wav(w.data(), w.size());
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.pcm.channels, 2u);
    EXPECT_EQ(r.pcm.sample_rate, 44100u);
    EXPECT_EQ(r.pcm.frames, 2u);
    EXPECT_FLOAT_EQ(r.pcm.samples[0], 0.5f);    // planar: L0 L1 R0 R1
    EXPECT_FLOAT_EQ(r.pcm.samples[1], 0.5f);
    EXPECT_FLOAT_EQ(r.pcm.samples[2], -0.5f);

    // 8-bit unsigned, 24-bit and 32-bit signed.
    const std::vector<uint8_t> d8 = {0xC0};
    w = wav_bytes(1, 1, 8000, 8, d8);
    r = detail::decode_wav(w.data(), w.size());
    ASSERT_TRUE(r.ok);
    EXPECT_FLOAT_EQ(r.pcm.samples[0], 0.5f);
    const std::vector<uint8_t> d24 = {0x00, 0x00, 0xC0};
    w = wav_bytes(1, 1, 8000, 24, d24);
    r = detail::decode_wav(w.data(), w.size());
    ASSERT_TRUE(r.ok);
    EXPECT_FLOAT_EQ(r.pcm.samples[0], -0.5f);
    const std::vector<uint8_t> d32 = {0x00, 0x00, 0x00, 0x40};
    w = wav_bytes(1, 1, 8000, 32, d32);
    r = detail::decode_wav(w.data(), w.size());
    ASSERT_TRUE(r.ok);
    EXPECT_FLOAT_EQ(r.pcm.samples[0], 0.5f);

    // float32 and WAVE_FORMAT_EXTENSIBLE (float sub-format).
    w = dc_wav(0.25f, 3);
    r = detail::decode_wav(w.data(), w.size());
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.pcm.frames, 3u);
    EXPECT_FLOAT_EQ(r.pcm.samples[2], 0.25f);
    std::vector<uint8_t> f32(4);
    const float q = -0.75f;
    std::memcpy(f32.data(), &q, 4);
    w = wav_bytes(0xFFFE, 1, 48000, 32, f32, 3);
    r = detail::decode_wav(w.data(), w.size());
    ASSERT_TRUE(r.ok);
    EXPECT_FLOAT_EQ(r.pcm.samples[0], -0.75f);
}

TEST(SonusWav, RejectsWhatItCannotPlay) {
    const std::vector<uint8_t> ogg = {'O', 'g', 'g', 'S', 0, 2, 0, 0, 0, 0, 0, 0, 0, 0};
    auto r = detail::decode_wav(ogg.data(), ogg.size());
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("WAV only"), std::string::npos);

    const std::vector<uint8_t> adpcm_data = {0, 0, 0, 0};
    auto w = wav_bytes(2, 1, 8000, 16, adpcm_data);   // MS ADPCM tag
    r = detail::decode_wav(w.data(), w.size());
    EXPECT_FALSE(r.ok);
    EXPECT_NE(r.error.find("compressed"), std::string::npos);

    w = wav_bytes(1, 1, 8000, 12, adpcm_data);
    EXPECT_FALSE(detail::decode_wav(w.data(), w.size()).ok);   // 12-bit
    w = wav_bytes(1, 9, 8000, 16, std::vector<uint8_t>(18, 0));
    EXPECT_FALSE(detail::decode_wav(w.data(), w.size()).ok);   // 9 channels
    w = wav_bytes(1, 1, 8000, 16, {});
    EXPECT_FALSE(detail::decode_wav(w.data(), w.size()).ok);   // no samples
    w = dc_wav(0.5f, 4);
    w.resize(20);                                              // cut inside fmt
    EXPECT_FALSE(detail::decode_wav(w.data(), w.size()).ok);
    EXPECT_FALSE(detail::load_wav_file("/nonexistent/ergo-audio-sonus.wav").ok);
}

// ---- log records ---------------------------------------------------------------------
namespace {
std::string log_text(const char* format, uint64_t a0, uint64_t a1, std::size_t n = 128) {
    std::vector<char> out(n);
    const std::size_t len = sonus_detail::format_log_record(format, a0, a1, out.data(), out.size());
    return std::string(out.data(), len);
}
} // namespace

TEST(SonusLog, FormatsEachConversionWithItsOwnFormat) {
    EXPECT_EQ(log_text("voice %u of %d", 3, static_cast<uint64_t>(-2)), std::string("voice 3 of -2"));
    EXPECT_EQ(log_text("%x/%X/%o", 255, 255), std::string("ff/FF/<?>"));
    EXPECT_EQ(log_text("%08llu%%", 42, 0), std::string("42%"));   // width and length are skipped
    double d = 0.5;
    uint64_t bits = 0;
    std::memcpy(&bits, &d, sizeof bits);
    EXPECT_EQ(log_text("gain %.2f %c", bits, 65), std::string("gain 0.5 A"));
    EXPECT_EQ(log_text("name %s", 0x1000, 0), std::string("name 0x1000"));   // never dereferenced
}

TEST(SonusLog, OddFormatsStayReadable) {
    EXPECT_EQ(log_text("bad %k and 100%", 1, 2), std::string("bad %k and 100%"));
    EXPECT_EQ(log_text(nullptr, 0, 0), std::string("(null format)"));
    EXPECT_EQ(log_text("%u %u %u", 1, 2), std::string("1 2 <?>"));
    EXPECT_EQ(log_text("abcdef", 0, 0, 4), std::string("abc"));   // cut at n - 1
    char one[1] = {'x'};
    EXPECT_EQ(sonus_detail::format_log_record("abc", 0, 0, one, 1), static_cast<std::size_t>(0));
    EXPECT_EQ(one[0], '\0');
}

// ---- options -------------------------------------------------------------------------
TEST(SonusEngine, OptionsAreCheckedAndOnlyTakenBeforeInitialize) {
    auto& e = Engine::instance();
    e.shutdown();
    sonus::Options bad = manual_options();
    bad.max_loaded_sounds = 0;
    EXPECT_FALSE(sonus::configure(bad));
    bad.max_loaded_sounds = 5000;
    EXPECT_FALSE(sonus::configure(bad));
    bad.max_loaded_sounds = 256;
    bad.output            = static_cast<sonus::Output>(9);
    EXPECT_FALSE(sonus::configure(bad));
    ASSERT_TRUE(sonus::configure(manual_options()));
    EXPECT_TRUE(sonus::options().output == sonus::Output::Manual);

    ASSERT_TRUE(e.initialize());
    EXPECT_TRUE(e.backend() == Backend::Sonus);
    EXPECT_EQ(std::string(e.backend_name()), "Sonus");
    EXPECT_TRUE(sonus::stats().running);
    EXPECT_EQ(sonus::stats().live_link_port, 0u);
    sonus::Options other = manual_options();
    other.max_loaded_sounds = 7;
    EXPECT_FALSE(sonus::configure(other));          // refused while initialized
    EXPECT_EQ(sonus::options().max_loaded_sounds, 256u);
    e.shutdown();
    EXPECT_FALSE(sonus::stats().running);
    EXPECT_FALSE(sonus::advance_output(1));          // not running
}

TEST(SonusEngine, ManualCaptureUsesCallerCapacityAndOwnerThread) {
    ASSERT_TRUE(start(manual_options()));
    const auto device = sonus::manual_device();
    ASSERT_NE(device.system, nullptr);
    ASSERT_TRUE(device.period_frames > 0);
    ASSERT_TRUE(device.channels > 0);
    std::vector<float> output(static_cast<size_t>(device.period_frames) * device.channels, 23.f);
    EXPECT_FALSE(sonus::advance_output(1, output.data(), device.period_frames - 1));
    EXPECT_EQ(output.front(), 23.f);
    std::thread other([&] {
        EXPECT_EQ(sonus::manual_device().system, nullptr);
        EXPECT_FALSE(sonus::advance_output(1, output.data(), device.period_frames));
    });
    other.join();
    Engine::instance().update();
    ASSERT_TRUE(sonus::advance_output(1, output.data(), device.period_frames));
    EXPECT_EQ(output.front(), 0.f);
    EXPECT_EQ(output.back(), 0.f);
    Engine::instance().shutdown();
    EXPECT_EQ(sonus::manual_device().system, nullptr);
}

TEST(SonusEngine, SilentOutputRunsInRealTime) {
    ASSERT_TRUE(start(sonus::Options{sonus::Output::Silent}));
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (sonus::stats().blocks_rendered < 8 && std::chrono::steady_clock::now() < end) {
        Engine::instance().update();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    EXPECT_GE(sonus::stats().blocks_rendered, 8u);   // Sonus' own timer drives it
    EXPECT_FALSE(sonus::advance_output(1));          // only the manual device is advanced by hand
    Engine::instance().shutdown();
}

// ---- browser unlock (Web Audio, Emscripten only) ---------------------------------------
// Natively there is no Web Audio context: both calls are no-ops returning false, before
// initialize(), while running (any output) and after shutdown(). Nothing else changes.
TEST(SonusEngine, WebAudioUnlockIsANoOpOutsideTheBrowser) {
    EXPECT_FALSE(sonus::resume_web_audio());
    EXPECT_FALSE(sonus::web_audio_running());
    ASSERT_TRUE(start(sonus::Options{sonus::Output::Silent}));
    EXPECT_FALSE(sonus::resume_web_audio());
    EXPECT_FALSE(sonus::web_audio_running());
    Engine::instance().update();
    EXPECT_TRUE(sonus::stats().running);
    Engine::instance().shutdown();
    EXPECT_FALSE(sonus::resume_web_audio());
    EXPECT_FALSE(sonus::web_audio_running());
}

// ---- playback ------------------------------------------------------------------------
TEST(SonusEngine, PlaysWithVolumeWithoutCopying) {
    TempDir tmp;
    const std::string dc = tmp.write("dc.wav", dc_wav(0.5f, 4800));
    ASSERT_TRUE(start());
    auto& e = Engine::instance();
    ASSERT_TRUE(run_until([] { return sonus::stats().blocks_rendered > 4; }));
    EXPECT_FLOAT_EQ(sonus::stats().output_peak, 0.0f);   // nothing played yet

    const SoundHandle h = e.load_sound(dc);
    ASSERT_NE(h, INVALID_SOUND);
    EXPECT_EQ(sonus::stats().sounds_held, 0u);   // as of the last update
    e.update();
    EXPECT_EQ(sonus::stats().sounds_held, 1u);   // one buffer for the sound
    const float full = play_and_measure(h, 1.0f, 1.0f);
    EXPECT_GT(full, 0.1f);
    const float half = play_and_measure(h, 0.5f, 1.0f);
    EXPECT_NEAR(half, full * 0.5f, full * 0.01f);
    // Out-of-range volumes are clamped like the FMOD backend: > 1 plays at 1, < 0 is silent.
    EXPECT_NEAR(play_and_measure(h, 7.0f, 1.0f), full, full * 0.01f);
    EXPECT_FLOAT_EQ(play_and_measure(h, -3.0f, 1.0f), 0.0f);

    // Three plays of one sound at once share its buffer and add up.
    run_until([] { return sonus::stats().plays_active == 0; });
    sonus::reset_output_peak();
    for (int i = 0; i < 3; ++i) e.play(h, 0.25f, 1.0f);
    e.update();
    EXPECT_EQ(sonus::stats().plays_active, 3u);
    EXPECT_EQ(sonus::stats().sounds_held, 1u);
    ASSERT_TRUE(run_until([] { return sonus::stats().plays_active == 0; }));
    EXPECT_NEAR(sonus::stats().output_peak, full * 0.75f, full * 0.01f);

    // Unloading stops the plays of the sound (like FMOD's Sound::release) and frees the buffer.
    e.play(h, 1.0f, 1.0f);
    e.update();
    EXPECT_EQ(sonus::stats().plays_active, 1u);
    e.unload_sound(h);
    ASSERT_TRUE(run_until([] { return sonus::stats().plays_active == 0 && sonus::stats().sounds_held == 0; }, 200));
    e.play(h, 1.0f, 1.0f);   // unloaded: nothing queued
    e.update();
    EXPECT_EQ(sonus::stats().plays_active, 0u);
    e.shutdown();
}

TEST(SonusEngine, PitchChangesTheLengthOfAPlay) {
    TempDir tmp;
    const std::string dc = tmp.write("dc.wav", dc_wav(0.5f, 24000));   // 0.5 s at 48 kHz
    ASSERT_TRUE(start());
    auto& e = Engine::instance();
    const SoundHandle h = e.load_sound(dc);
    ASSERT_NE(h, INVALID_SOUND);
    int normal = 0, fast = 0, slow = 0, low = 0;
    EXPECT_GT(play_and_measure(h, 1.0f, 1.0f, &normal), 0.0f);
    EXPECT_GT(play_and_measure(h, 1.0f, 2.0f, &fast), 0.0f);
    EXPECT_GT(play_and_measure(h, 1.0f, 0.5f, &slow), 0.0f);
    // 24000 frames = 93.75 periods of 256; the render-ahead adds a few to each.
    EXPECT_GT(normal, 90);
    EXPECT_LT(normal, 110);
    EXPECT_NEAR(static_cast<double>(fast), static_cast<double>(normal) / 2.0, 8.0);
    EXPECT_NEAR(static_cast<double>(slow), static_cast<double>(normal) * 2.0, 8.0);
    // Below Sonus' range (1/16) the pitch is clamped to it and said so: 16 times as long.
    const SoundHandle short_dc = e.load_sound(tmp.write("short.wav", dc_wav(0.5f, 2400)));
    int base = 0;
    EXPECT_GT(play_and_measure(short_dc, 1.0f, 1.0f, &base), 0.0f);
    EXPECT_GT(play_and_measure(short_dc, 1.0f, 0.01f, &low), 0.0f);
    EXPECT_NEAR(static_cast<double>(low), (static_cast<double>(base) - 4.0) * 16.0 + 4.0, 24.0);
    e.shutdown();
}

TEST(SonusEngine, FailuresAreValuesNotCrashes) {
    TempDir tmp;
    const std::string ogg = tmp.write("music.ogg", {'O', 'g', 'g', 'S', 0, 2, 0, 0, 0, 0, 0, 0, 0, 0});
    const std::string dc  = tmp.write("dc.wav", dc_wav(0.5f, 4800));
    auto& e = Engine::instance();
    e.shutdown();
    EXPECT_EQ(e.load_sound(dc), INVALID_SOUND);   // not initialized

    sonus::Options o = manual_options();
    o.max_loaded_sounds = 2;
    ASSERT_TRUE(start(o));
    EXPECT_EQ(e.load_sound(ogg), INVALID_SOUND);   // not WAV: an explicit failure
    EXPECT_EQ(e.load_sound(tmp.write("missing-dir/none.wav", {})), INVALID_SOUND);
    EXPECT_EQ(e.load_sound("/nonexistent/ergo.wav"), INVALID_SOUND);
    // Room for two sounds: the third load fails (and is logged).
    const SoundHandle a = e.load_sound(dc);
    const SoundHandle b = e.load_sound(dc);
    ASSERT_NE(a, INVALID_SOUND);
    ASSERT_NE(b, INVALID_SOUND);
    EXPECT_EQ(e.load_sound(dc), INVALID_SOUND);
    // A released buffer counts until Sonus gives it back; then the room is there again.
    e.unload_sound(a);
    ASSERT_TRUE(run_until([] { return sonus::stats().sounds_held == 1; }, 200));
    EXPECT_NE(e.load_sound(dc), INVALID_SOUND);

    // Plays are not limited by the sounds: five plays of one sound start.
    for (int i = 0; i < 5; ++i) e.play(b);
    e.update();
    EXPECT_EQ(sonus::stats().plays_active, 5u);
    EXPECT_EQ(sonus::stats().dropped_plays, 0u);
    e.play(9999);            // unknown handle
    e.play(INVALID_SOUND);
    e.unload_sound(9999);
    e.update();
    EXPECT_EQ(sonus::stats().plays_active, 5u);
    e.shutdown();            // stops the plays, frees the buffers
    EXPECT_EQ(sonus::stats().plays_active, 0u);
    EXPECT_EQ(sonus::stats().sounds_held, 0u);
}

TEST(SonusEngine, OtherThreadsLoadAndPlayTheOwnerUpdates) {
    TempDir tmp;
    const std::string dc = tmp.write("dc.wav", dc_wav(0.5f, 4800));
    ASSERT_TRUE(start());
    auto& e = Engine::instance();
    SoundHandle h = INVALID_SOUND;
    // load_sound() and play() work from any thread; update() / shutdown() / advance_output()
    // only on the initializing thread.
    std::thread other([&] {
        h = e.load_sound(dc);   // the buffer is made by the owner's next update()
        e.play(h);
        e.update();             // logged and ignored
        e.shutdown();           // logged and ignored
        EXPECT_FALSE(sonus::advance_output(1));
    });
    other.join();
    ASSERT_NE(h, INVALID_SOUND);
    EXPECT_TRUE(e.is_initialized());
    EXPECT_EQ(sonus::stats().plays_active, 0u);   // the other thread's update() started nothing
    e.update();
    EXPECT_EQ(sonus::stats().sounds_held, 1u);
    EXPECT_EQ(sonus::stats().plays_active, 1u);
    std::thread unloader([&] { e.unload_sound(h); });
    unloader.join();
    ASSERT_TRUE(run_until([] { return sonus::stats().sounds_held == 0 && sonus::stats().plays_active == 0; }, 200));
    e.shutdown();
    EXPECT_FALSE(e.is_initialized());
}

// A sound made by Figmentum's physical model (tests/audio/fixtures/figmentum/README.md)
// plays through Sonus at the level and for the length the file holds. The reference is a
// DC level of the same rate and length, so the check needs neither the mix gain nor
// Sonus' block size: the peaks scale with the samples and the lengths are equal.
// The file is 44.1 kHz and Sonus mixes at 48 kHz: the resampler rounds the sharp
// transients of the glass impact, so the played peak is below the file's (measured
// 0.88 of it on Windows / MSVC 2026-11-30; the same samples labelled 48 kHz play at
// 1.00 within 5 %). The check therefore bounds the level from both sides instead of
// asking for the file's peak exactly.
TEST(SonusEngine, PlaysAFigmentumSound) {
    const fs::path wav = fs::path(ERGO_AUDIO_TEST_FIXTURES) / "figmentum" / "impact_glass.wav";
    std::ifstream in(wav, std::ios::binary);
    ASSERT_TRUE(in.good());   // the fixture is in the source tree
    const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const auto decoded = detail::decode_wav(bytes.data(), bytes.size());
    ASSERT_TRUE(decoded.ok);
    ASSERT_EQ(decoded.pcm.channels, 1u);
    float file_peak = 0.0f;
    for (const float s : decoded.pcm.samples) file_peak = std::max(file_peak, std::fabs(s));
    ASSERT_TRUE(file_peak > 0.05f);   // an audible sound, not silence

    TempDir tmp;
    const std::string dc = tmp.write("dc.wav", dc_wav(0.5f, decoded.pcm.frames, decoded.pcm.sample_rate));
    ASSERT_TRUE(start());
    auto& e = Engine::instance();
    const SoundHandle sound = e.load_sound(wav.string());
    const SoundHandle level = e.load_sound(dc);
    ASSERT_NE(sound, INVALID_SOUND);
    ASSERT_NE(level, INVALID_SOUND);
    e.update();

    int level_periods = 0, sound_periods = 0;
    const float level_peak = play_and_measure(level, 1.0f, 1.0f, &level_periods);
    const float sound_peak = play_and_measure(sound, 1.0f, 1.0f, &sound_periods);
    ASSERT_TRUE(level_peak > 0.0f);
    ASSERT_TRUE(sound_peak > 0.0f);
    const float expected = file_peak / 0.5f;   // the sound's peak relative to the 0.5 level
    EXPECT_GE(sound_peak / level_peak, expected * 0.80f);   // not muted or cut by the mix
    EXPECT_LE(sound_peak / level_peak, expected * 1.05f);   // no gain, no clipping overshoot
    EXPECT_NEAR(sound_periods, level_periods, 1);   // the whole file plays, no longer
    e.shutdown();
}

#if defined(ERGO_AUDIO_SONUS_TEST_LIVELINK) && !defined(_WIN32)
TEST(SonusEngine, LiveLinkListensOnTheConfiguredPort) {
    auto& e = Engine::instance();
    e.shutdown();
    sonus::Options o = manual_options();
    o.live_link = true;
    bool up = false;
    uint16_t port = 0;
    // A free port near a per-process base (like Sonus' own tests).
    for (int i = 0; i < 32 && !up; ++i) {
        port        = static_cast<uint16_t>(30000 + (ERGO_TEST_GETPID() * 7 + i * 101) % 20000);
        o.live_link_port = port;
        ASSERT_TRUE(sonus::configure(o));
        up = e.initialize();
    }
    ASSERT_TRUE(up);
    EXPECT_EQ(sonus::stats().live_link_port, port);
    const int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_TRUE(fd >= 0);
    sockaddr_in a{};
    a.sin_family      = AF_INET;
    a.sin_port        = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    EXPECT_EQ(::connect(fd, reinterpret_cast<const sockaddr*>(&a), sizeof a), 0);
    ::close(fd);
    e.shutdown();
    ASSERT_TRUE(sonus::configure(manual_options()));
}
#endif
