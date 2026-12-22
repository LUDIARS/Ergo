// Stroke simplification, normalisation, eraser distances (§6.3) and the §11 endpoint rules.
#include <vector>

#include "ergo/live_review/stroke.h"
#include "ergo/live_review/transport.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;

TEST(LiveReviewStroke, StraightLineKeepsEnds) {
    std::vector<PointPx> line;
    for (int i = 0; i <= 100; ++i) line.push_back(PointPx{static_cast<float>(i), 0.5f * (i % 2)});
    const auto out = simplify_stroke(line, 1.5f, 512);
    ASSERT_EQ(out.size(), std::size_t{2});
    EXPECT_FLOAT_EQ(out.front().x, 0.0f);
    EXPECT_FLOAT_EQ(out.back().x, 100.0f);
}

TEST(LiveReviewStroke, CornerIsKept) {
    const std::vector<PointPx> l{{0, 0}, {50, 0}, {100, 0}, {100, 50}, {100, 100}};
    const auto out = simplify_stroke(l, 1.5f, 512);
    ASSERT_EQ(out.size(), std::size_t{3});
    EXPECT_FLOAT_EQ(out[1].x, 100.0f);
    EXPECT_FLOAT_EQ(out[1].y, 0.0f);
}

TEST(LiveReviewStroke, MaxPointsRaisesTolerance) {
    std::vector<PointPx> zigzag;
    for (int i = 0; i < 2000; ++i) zigzag.push_back(PointPx{static_cast<float>(i), (i % 2) ? 40.0f : 0.0f});
    const auto out = simplify_stroke(zigzag, 1.5f, 512);
    EXPECT_LE(out.size(), std::size_t{512});
    EXPECT_GE(out.size(), std::size_t{2});
}

TEST(LiveReviewStroke, NormalizeClampsAndKeepsInside) {
    const Viewport vp{1920, 1080, 1.0f};
    EXPECT_EQ(normalize_coord(960.0f, 1920.0f), 5000);
    EXPECT_EQ(normalize_coord(-5.0f, 1920.0f), 0);
    EXPECT_EQ(normalize_coord(5000.0f, 1920.0f), 10000);
    const NormRect r = normalize_rect(RectPx{1900.0f, 1070.0f, 100.0f, 100.0f}, vp);
    EXPECT_LE(r.x + r.w, 10000);
    EXPECT_LE(r.y + r.h, 10000);
    EXPECT_GE(r.w, 1);
    const NormRect neg = normalize_rect(RectPx{100.0f, 100.0f, -50.0f, -50.0f}, vp);
    EXPECT_EQ(neg.x, normalize_coord(50.0f, 1920.0f));
}

TEST(LiveReviewStroke, EraserDistances) {
    const Viewport vp{1000, 1000, 1.0f};
    const Stroke s = normalize_stroke({{100, 100}, {200, 100}}, vp);
    EXPECT_NEAR(distance_to_stroke(PointPx{150, 104}, s, vp), 4.0f, 0.01f);
    const NormRect r = normalize_rect(RectPx{100, 100, 100, 100}, vp);
    EXPECT_NEAR(distance_to_frame(PointPx{150, 150}, r, vp), 50.0f, 0.01f);  // the inside is not the frame
    EXPECT_NEAR(distance_to_frame(PointPx{150, 98}, r, vp), 2.0f, 0.01f);
}

TEST(LiveReviewEndpoint, Section11Rules) {
    EXPECT_TRUE(check_endpoint("https://pf.example.com") == EndpointCheck::Ok);
    EXPECT_TRUE(check_endpoint("http://127.0.0.1:8080") == EndpointCheck::Ok);
    EXPECT_TRUE(check_endpoint("http://localhost:8080/base") == EndpointCheck::Ok);
    EXPECT_TRUE(check_endpoint("http://[::1]:9000") == EndpointCheck::Ok);
    EXPECT_TRUE(check_endpoint("http://pf.example.com") == EndpointCheck::HttpNotLoopback);
    EXPECT_TRUE(check_endpoint("ftp://pf.example.com") == EndpointCheck::BadScheme);
    EXPECT_TRUE(check_endpoint("https://user:pw@pf.example.com") == EndpointCheck::Credentials);
    EXPECT_TRUE(check_endpoint("https://pf.example.com/?a=1") == EndpointCheck::QueryOrFragment);
    EXPECT_TRUE(check_endpoint("https://pf.example.com/#x") == EndpointCheck::QueryOrFragment);
    EXPECT_TRUE(check_endpoint("") == EndpointCheck::Empty);
    EXPECT_TRUE(check_endpoint("https://pf.example.com:abc") == EndpointCheck::BadHost);
    EXPECT_TRUE(check_endpoint("http://127.0.0.1.evil.com") == EndpointCheck::HttpNotLoopback);
}

TEST(LiveReviewEndpoint, RevisionTasksUrl) {
    EXPECT_EQ(revision_tasks_url("https://pf.example.com/", "proj_1"),
              std::string("https://pf.example.com/api/projects/proj_1/revision-tasks"));
    EXPECT_EQ(revision_tasks_url("https://pf.example.com", "a/b"), std::string());
    EXPECT_EQ(revision_tasks_url("http://pf.example.com", "p"), std::string());
}
