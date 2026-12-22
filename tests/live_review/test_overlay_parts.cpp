// ergo_live_review_overlay's window- and GPU-free parts: the live stroke as dots (EG-LR-8), the capture hand-over
// (§5.2) and the swapchain pixel order.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

#include "capture_queue.h"
#include "frame_pixels.h"
#include "stroke_dots.h"

using namespace ergo::live_review;
using namespace ergo::live_review::detail;

TEST(OverlayStrokeDots, EmptyStrokeDrawsNothing) {
    LiveStroke s;
    EXPECT_TRUE(stroke_dots(s, 1.0f).empty());
}

TEST(OverlayStrokeDots, DotsAreCloseEnoughToReadAsALine) {
    LiveStroke s;
    s.width  = 3.0f;
    s.points = {PointPx{10.0f, 10.0f}, PointPx{110.0f, 10.0f}};
    const auto dots = stroke_dots(s, 2.0f);  // physical: width 6, from (20,20) to (220,20)
    ASSERT_TRUE(dots.size() >= 2u);
    EXPECT_FLOAT_EQ(dots.front().x, 20.0f);
    EXPECT_FLOAT_EQ(dots.back().x, 220.0f);
    EXPECT_FLOAT_EQ(dots.front().size, 6.0f);
    for (std::size_t i = 1; i < dots.size(); ++i) {
        EXPECT_TRUE(std::fabs(dots[i].x - dots[i - 1].x) <= 2.0f + 1e-4f);  // at most width / 3 apart
        EXPECT_FLOAT_EQ(dots[i].y, 20.0f);
    }
    EXPECT_FLOAT_EQ(dots.front().r, 230.0f / 255.0f);
    EXPECT_FLOAT_EQ(dots.front().a, 1.0f);
}

TEST(OverlayStrokeDots, OnePointIsOneDotAndTheCountIsCapped) {
    LiveStroke s;
    s.points = {PointPx{5.0f, 5.0f}};
    EXPECT_EQ(stroke_dots(s, 1.0f).size(), 1u);
    s.points = {PointPx{0.0f, 0.0f}, PointPx{10000.0f, 0.0f}};
    EXPECT_EQ(stroke_dots(s, 1.0f, 100).size(), 100u);
}

TEST(OverlayCaptureQueue, RequestsWaitForTheRenderThread) {
    CaptureQueue q;
    int          got_image = 0;
    q.request([&](std::optional<Image> img) {
        if (img && img->width == 2) ++got_image;
    });
    q.request([&](std::optional<Image> img) {
        if (img && img->width == 2) ++got_image;
    });
    EXPECT_EQ(q.waiting(), 2u);
    EXPECT_FALSE(q.in_flight());
    ASSERT_TRUE(q.consume_request());  // both read from the same frame
    EXPECT_TRUE(q.in_flight());
    EXPECT_FALSE(q.consume_request()); // nothing more waits
    Image img;
    img.width  = 2;
    img.height = 1;
    img.rgba.assign(8, 0);
    q.publish(img);
    EXPECT_EQ(got_image, 2);
    EXPECT_FALSE(q.in_flight());
}

TEST(OverlayCaptureQueue, ARequestDuringACaptureWaitsForTheNextFrame) {
    CaptureQueue q;
    int          first = 0, second = 0;
    q.request([&](std::optional<Image>) { ++first; });
    ASSERT_TRUE(q.consume_request());
    q.request([&](std::optional<Image>) { ++second; });
    EXPECT_FALSE(q.consume_request());  // one capture in flight at a time
    q.publish_failure();
    EXPECT_EQ(first, 1);
    EXPECT_EQ(second, 0);
    ASSERT_TRUE(q.consume_request());
    q.publish_failure();
    EXPECT_EQ(second, 1);
}

TEST(OverlayCaptureQueue, FailuresAndShutdownGiveNoImage) {
    CaptureQueue q;
    int          none = 0;
    auto         count_none = [&](std::optional<Image> img) {
        if (!img) ++none;
    };
    q.request(count_none);
    ASSERT_TRUE(q.consume_request());
    q.request(count_none);
    q.fail_all();
    EXPECT_EQ(none, 2);
    EXPECT_EQ(q.waiting(), 0u);
    EXPECT_FALSE(q.in_flight());
}

TEST(OverlayCaptureQueue, RequestsFromAnotherThread) {
    CaptureQueue q;
    std::thread  t([&] { q.request([](std::optional<Image>) {}); });
    t.join();
    EXPECT_TRUE(q.consume_request());
}

TEST(OverlayFramePixels, SwapchainOrderOfFormats) {
    EXPECT_EQ(swapchain_order(44), SwapchainOrder::Bgra);  // VK_FORMAT_B8G8R8A8_UNORM
    EXPECT_EQ(swapchain_order(50), SwapchainOrder::Bgra);  // VK_FORMAT_B8G8R8A8_SRGB
    EXPECT_EQ(swapchain_order(37), SwapchainOrder::Rgba);  // VK_FORMAT_R8G8B8A8_UNORM
    EXPECT_EQ(swapchain_order(43), SwapchainOrder::Rgba);  // VK_FORMAT_R8G8B8A8_SRGB
    EXPECT_EQ(swapchain_order(64), SwapchainOrder::Unsupported);  // A2B10G10R10
}

TEST(OverlayFramePixels, BgraBecomesOpaqueRgbaTopDown) {
    // 2×2, rows of 12 bytes (padding after each row of 8).
    const std::vector<std::uint8_t> bgra = {
        1, 2, 3, 0, 4, 5, 6, 9, 0xEE, 0xEE, 0xEE, 0xEE,
        7, 8, 9, 0, 10, 11, 12, 0, 0xEE, 0xEE, 0xEE, 0xEE,
    };
    const Image img = image_from_swapchain(bgra.data(), 2, 2, 12, SwapchainOrder::Bgra);
    ASSERT_EQ(img.width, 2);
    ASSERT_EQ(img.rgba.size(), 16u);
    EXPECT_FALSE(img.bottom_up);
    const std::vector<std::uint8_t> want = {3, 2, 1, 255, 6, 5, 4, 255, 9, 8, 7, 255, 12, 11, 10, 255};
    EXPECT_TRUE(img.rgba == want);
    const Image rgba = image_from_swapchain(bgra.data(), 1, 1, 12, SwapchainOrder::Rgba);
    ASSERT_EQ(rgba.rgba.size(), 4u);
    EXPECT_EQ(rgba.rgba[0], 1);
    EXPECT_EQ(rgba.rgba[3], 255);
    EXPECT_TRUE(image_from_swapchain(bgra.data(), 2, 2, 4, SwapchainOrder::Bgra).rgba.empty());  // short rows
}
