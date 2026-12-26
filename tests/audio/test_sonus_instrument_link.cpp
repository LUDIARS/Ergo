// A real ergo_audio note on the existing Studio profiler, without a project or bank.
#include "../studio/sonus_test_game.h"
#include "ergo/audio/sonus_instrument.h"
#include "ergo/audio/sonus_options.h"
#include "plugins/sonus/sonus_link.h"

#include "gtest/gtest.h"

#include <chrono>
#include <thread>
#include <vector>

namespace {
using namespace ergo::audio;
namespace studio = ergo::studio::plugins::sonus;

struct AudioSession {
    ~AudioSession() { shutdown(); }
};

bool wait_for_voices(studio::SonusLink& link, uint32_t voices) {
    const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    do {
        update();
        if (!sonus::advance_output(1)) return false;
        link.tick();
        const auto view = link.shown();
        if (view.state == studio::LinkState::Online && view.real_voices == voices) return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (std::chrono::steady_clock::now() < limit);
    return false;
}

TEST(SonusInstrument, StudioSeesPressAndRelease) {
    AudioSession audio;
    sonus::Options options;
    options.output = sonus::Output::Manual;
    options.block_frames = 128;
    options.live_link = true;
    for (int i = 0; i < 32 && !Engine::instance().is_initialized(); ++i) {
        options.live_link_port = sonus_test::candidate_port(i);
        ASSERT_TRUE(sonus::configure(options));
        initialize();
    }
    ASSERT_TRUE(Engine::instance().is_initialized());
    studio::SonusLink link;
    ASSERT_TRUE(link.connect("127.0.0.1", options.live_link_port).empty());
    ASSERT_TRUE(wait_for_voices(link, 0));
    ASSERT_EQ(link.shown().sample_rate, 48000u);
    ASSERT_EQ(link.shown().block_size, 128u);
    const std::vector<float> mono(48000 * 4, 0.1f);
    const auto sample = load_sound_pcm(mono.data(), mono.size(), 48000);
    const auto note = sonus::note_on(sample, 69, 69, 100);
    ASSERT_TRUE(note);
    ASSERT_TRUE(wait_for_voices(link, 1));
    ASSERT_TRUE(sonus::note_off(note));
    EXPECT_TRUE(wait_for_voices(link, 0));
    link.disconnect();
}

// What the Studio's profiler shows while a quantized key is held back by a stopped song.
TEST(SonusInstrument, StudioSeesQuantizedPressAfterHold) {
    AudioSession audio;
    sonus::Options options;
    options.output = sonus::Output::Manual;
    options.block_frames = 128;
    options.live_link = true;
    for (int i = 0; i < 32 && !Engine::instance().is_initialized(); ++i) {
        options.live_link_port = sonus_test::candidate_port(i);
        ASSERT_TRUE(sonus::configure(options));
        initialize();
    }
    ASSERT_TRUE(Engine::instance().is_initialized());
    studio::SonusLink link;
    ASSERT_TRUE(link.connect("127.0.0.1", options.live_link_port).empty());
    ASSERT_TRUE(wait_for_voices(link, 0));
    const std::vector<float> mono(48000 * 4, 0.1f);
    const auto sample = load_sound_pcm(mono.data(), mono.size(), 48000);
    ASSERT_TRUE(sonus::start_transport(120));
    ASSERT_TRUE(sonus::pause_transport());
    update();
    ASSERT_TRUE(sonus::advance_output(8));
    const auto note = sonus::note_on(sample, 69, 69, 100, 1, sonus::When::grid(8));
    ASSERT_TRUE(note);
    for (int i = 0; i < 200; ++i) { // over a quarter note of output
        update();
        ASSERT_TRUE(sonus::advance_output(1));
        link.tick();
        ASSERT_EQ(link.shown().real_voices, 0u);
    }
    ASSERT_TRUE(sonus::resume_transport());
    ASSERT_TRUE(wait_for_voices(link, 1));
    ASSERT_TRUE(sonus::note_off(note));
    EXPECT_TRUE(wait_for_voices(link, 0));
    link.disconnect();
}
} // namespace
