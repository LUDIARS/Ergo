// The C bridge (§5.4): caller buffers and their lengths, pause tokens, input capture, CSS coordinates,
// capture (top-down), layout.
#include <cstring>
#include <string>
#include <vector>

#include "ergo/live_review/bridge.h"
#include "ergo/live_review/c_bridge.h"
#include "fakes.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;
using namespace lrtest;

namespace {

struct Rig {
    FakePause      pause;
    FakeGate       gate;
    FakeCapture    capture;
    FakeLayout     layout;
    FakeJump       jump;
    FakeBoundaries boundaries;

    BridgeDeps deps() {
        BridgeDeps d;
        d.pause      = &pause;
        d.input_gate = &gate;
        d.capture    = &capture;
        d.layout     = &layout;
        d.jump       = &jump;
        d.boundaries = {&boundaries};
        return d;
    }
};

/// Installs the bridge for one test and uninstalls it afterwards.
struct Installed {
    explicit Installed(Bridge& b) { install_bridge(&b); }
    ~Installed() { install_bridge(nullptr); }
};

} // namespace

TEST(LiveReviewCBridge, NothingInstalled) {
    install_bridge(nullptr);
    char buf[16];
    EXPECT_EQ(ergo_lr_state_json(buf, sizeof(buf)), -1);
    EXPECT_EQ(ergo_lr_pause_acquire("x"), 0u);
    EXPECT_EQ(ergo_lr_capture_poll(nullptr, nullptr), -1);
}

TEST(LiveReviewCBridge, BufferLengths) {
    const std::string json = "{\"a\":1}";  // 7 bytes
    char buf[16];
    std::memset(buf, 'z', sizeof(buf));
    EXPECT_EQ(write_json_to_buffer(json, buf, 8), 7);  // exactly fits with the NUL
    EXPECT_EQ(std::string(buf), json);

    std::memset(buf, 'z', sizeof(buf));
    EXPECT_EQ(write_json_to_buffer(json, buf, 7), 7);  // one byte short: empty string, length returned
    EXPECT_EQ(buf[0], '\0');
    EXPECT_EQ(buf[1], 'z');                            // nothing else written

    EXPECT_EQ(write_json_to_buffer(json, nullptr, 0), 7);  // size query
    EXPECT_EQ(write_json_to_buffer(json, buf, 0), 7);
    EXPECT_EQ(buf[1], 'z');
}

TEST(LiveReviewCBridge, RetryWithReturnedLength) {
    Rig rig;
    Bridge bridge(rig.deps());
    Installed installed(bridge);
    char small[4];
    const int32_t need = ergo_lr_jump_targets_json(small, sizeof(small));
    ASSERT_TRUE(need > 4);
    EXPECT_EQ(small[0], '\0');
    std::vector<char> buf(static_cast<std::size_t>(need) + 1);
    EXPECT_EQ(ergo_lr_jump_targets_json(buf.data(), need + 1), need);
    EXPECT_EQ(std::string(buf.data()),
              std::string("[{\"id\":\"title\",\"label\":\"Title\",\"layoutId\":\"01JTITLE\"},"
                          "{\"id\":\"stage2\",\"label\":\"Stage 2\",\"layoutId\":\"\"}]"));
}

TEST(LiveReviewCBridge, PauseTokensAreTheBridgesOwn) {
    Rig rig;
    const std::uint32_t host_token = rig.pause.acquire("host");
    {
        Bridge bridge(rig.deps());
        Installed installed(bridge);
        const uint32_t t = ergo_lr_pause_acquire("web");
        ASSERT_NE(t, 0u);
        EXPECT_EQ(ergo_lr_is_paused(), 1);
        ergo_lr_pause_release(host_token);  // not handed out by the bridge: ignored
        EXPECT_TRUE(rig.pause.held.count(host_token) == 1);
        ergo_lr_pause_acquire("web2");
    }
    EXPECT_EQ(rig.pause.held.size(), std::size_t{1});  // the bridge's two released on destruction
}

TEST(LiveReviewCBridge, InputCaptureAllBlocksTheGame) {
    Rig rig;
    {
        Bridge bridge(rig.deps());
        Installed installed(bridge);
        ergo_lr_set_input_capture(ERGO_LR_INPUT_CAPTURE_ALL);
        EXPECT_TRUE(rig.gate.blocked);
        EXPECT_EQ(ergo_lr_input_capture(), ERGO_LR_INPUT_CAPTURE_ALL);
        ergo_lr_set_input_capture(ERGO_LR_INPUT_CAPTURE_POINTER);
        EXPECT_FALSE(rig.gate.blocked);
        ergo_lr_set_input_capture(ERGO_LR_INPUT_CAPTURE_ALL);
        EXPECT_TRUE(rig.gate.blocked);
        char buf[256];
        ASSERT_TRUE(ergo_lr_state_json(buf, sizeof(buf)) > 0);
        EXPECT_TRUE(std::string(buf).find("\"inputCapture\":\"all\"") != std::string::npos);
    }
    EXPECT_FALSE(rig.gate.blocked);  // destroyed while "all": lifted
}

TEST(LiveReviewCBridge, BoundariesAndViewportInCssPx) {
    Rig rig;
    Boundary b = hp_bar();
    b.rect = RectPx{100, 50, 200, 40};
    rig.boundaries.result = {b};
    Bridge bridge(rig.deps());
    Installed installed(bridge);
    bridge.set_viewport(Viewport{1280, 720, 2.0f}, CssViewport{10, 20, 640, 360});  // CSS = app / 2
    char buf[512];
    ASSERT_TRUE(ergo_lr_boundaries_json(60.0f, 45.0f, buf, sizeof(buf)) > 0);
    EXPECT_TRUE(std::string(buf).find("\"rect\":[60,45,100,20]") != std::string::npos);
    EXPECT_TRUE(std::string(buf).find("\"editable\":true") != std::string::npos);
    ASSERT_TRUE(ergo_lr_viewport_json(buf, sizeof(buf)) > 0);
    EXPECT_EQ(std::string(buf), std::string("{\"x\":10,\"y\":20,\"width\":640,\"height\":360,\"scale\":2}"));
}

TEST(LiveReviewCBridge, SceneAndJump) {
    Rig rig;
    Bridge bridge(rig.deps());
    Installed installed(bridge);
    EXPECT_EQ(ergo_lr_jump("title"), 1);
    char buf[128];
    ASSERT_TRUE(ergo_lr_scene_json(buf, sizeof(buf)) > 0);
    EXPECT_EQ(std::string(buf), std::string("{\"layoutId\":\"01JTITLE\",\"frameId\":\"\",\"name\":\"Title\"}"));
}

TEST(LiveReviewCBridge, CaptureIsTurnedTopDown) {
    Rig rig;
    Bridge bridge(rig.deps());
    Installed installed(bridge);
    EXPECT_EQ(ergo_lr_capture_poll(nullptr, nullptr), -1);  // nothing requested
    ASSERT_EQ(ergo_lr_capture_request(), 1);
    int32_t w = 0;
    int32_t h = 0;
    EXPECT_EQ(ergo_lr_capture_poll(&w, &h), 0);  // pending
    Image img = FakeCapture::image(1, 2);
    img.rgba = {1, 1, 1, 1, 2, 2, 2, 2};  // bottom row first (glReadPixels)
    img.bottom_up = true;
    rig.capture.pending[0](img);
    ASSERT_EQ(ergo_lr_capture_poll(&w, &h), 1);
    EXPECT_EQ(w, 1);
    EXPECT_EQ(h, 2);
    std::uint8_t small[4];
    EXPECT_EQ(ergo_lr_capture_copy(small, 4), 8);  // too small: nothing copied, size returned
    std::uint8_t out[8];
    ASSERT_EQ(ergo_lr_capture_copy(out, 8), 8);
    EXPECT_EQ(out[0], 2);  // the top row comes first
    EXPECT_EQ(out[4], 1);
    EXPECT_EQ(ergo_lr_capture_copy(out, 8), -1);  // copied once, then forgotten
}

TEST(LiveReviewCBridge, LayoutApplyAndRevert) {
    Rig rig;
    Bridge bridge(rig.deps());
    Installed installed(bridge);
    bridge.set_viewport(Viewport{1280, 720, 1.0f}, CssViewport{0, 0, 640, 360});
    EXPECT_EQ(ergo_lr_layout_editable("hud/hp_bar"), 1);
    char buf[128];
    ASSERT_TRUE(ergo_lr_layout_apply("hud/hp_bar", 10, 20, 30, 40, buf, sizeof(buf)) > 0);
    EXPECT_EQ(std::string(buf), std::string("{\"unit\":\"px\",\"x\":10,\"y\":20,\"w\":30,\"h\":40}"));
    EXPECT_FLOAT_EQ(rig.layout.applied["hud/hp_bar"].x, 20.0f);  // CSS → app px
    ergo_lr_layout_revert("hud/hp_bar");
    EXPECT_TRUE(rig.layout.applied.empty());
    rig.layout.refuse = true;
    EXPECT_EQ(ergo_lr_layout_apply("hud/hp_bar", 1, 1, 1, 1, buf, sizeof(buf)), -1);
}
