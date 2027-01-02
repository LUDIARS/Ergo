#include "gtest/gtest.h"

#include "ergo/figure/figure_frame.h"
#include "synthetic_figure.h"

#include <cmath>
#include <cstring>

using namespace ergo::figure;

namespace {

Figure probe() {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    parse_figure(bytes.data(), bytes.size(), f, error);
    return f;
}

/// 原点を、 横 yaw 度から見るカメラ。
FigureView camera(float yaw) {
    const float a = yaw * 3.14159265f / 180;
    FigureView v;
    v.view = look_at({std::sin(a) * 6, 0, std::cos(a) * 6}, {0, 0, 0}, {0, 1, 0});
    v.projection = {1, 0, 0, 0, 0, -1, 0, 0, 0, 0, -0.05f, 0, 0, 0, -0.005f, 1};
    v.width = 400;
    v.height = 1800;
    return v;
}

float at(const std::vector<std::uint8_t>& b, std::size_t o) {
    float f;
    std::memcpy(&f, b.data() + o, 4);
    return f;
}

}  // namespace

TEST(FigureFrame, MatrixHelpersAgree) {
    const Mat4 m = compose({1, 2, 3}, {0, 0.6f, 0, 0.8f}, {2, 2, 2}), i = mul(m, inverse(m));
    const Mat4 e = mat4_identity();
    for (int k = 0; k < 16; ++k) EXPECT_NEAR(i[k], e[k], 1e-5);
}

TEST(FigureFrame, LightFollowsTheCamera) {
    const Figure f = probe();
    for (const float yaw : {0.0f, 50.0f, -130.0f}) {
        const FigureFrame r = begin_frame(f, camera(yaw));
        // カメラから見た向きは、 どこから見ても同じ
        EXPECT_NEAR(r.light_view[0], std::sin(34 * 3.14159265 / 180) * std::cos(36 * 3.14159265 / 180), 1e-4);
        EXPECT_NEAR(r.light_view[1], std::sin(36 * 3.14159265 / 180), 1e-4);
    }
}

TEST(FigureFrame, TheGameCanTakeOverTheLight) {
    const Figure f = probe();
    FigureView v = camera(70);
    v.light = Vec3{0, 2, 0};
    const FigureFrame r = begin_frame(f, v);
    EXPECT_NEAR(r.light[1], 1, 1e-6);
    const Vec3 c = transform_point(r.shadow_lookup, f.light.target);  // 影の範囲の真ん中
    EXPECT_NEAR(c[0], 0.5f, 1e-4);
    EXPECT_NEAR(c[1], 0.5f, 1e-4);
    EXPECT_GT(c[2], 0);
    EXPECT_LT(c[2], 1);
}

TEST(FigureFrame, LinesKeepTheirShareOfATallScreen) {
    const Figure f = probe();
    std::vector<std::uint8_t> b(96);
    fill_values(f, f.draws[0], begin_frame(f, camera(0)), b.data());
    EXPECT_FLOAT_EQ(at(b, 88), 4);     // 高さ 1800 は、 900 の 2 倍
    EXPECT_FLOAT_EQ(at(b, 80), 400);
    EXPECT_FLOAT_EQ(at(b, 84), 1800);
    EXPECT_FLOAT_EQ(at(b, 64), 0.25f); // ファイルの値はそのまま
    FigureView low = camera(0);
    low.height = 300;
    fill_values(f, f.draws[0], begin_frame(f, low), b.data());
    EXPECT_FLOAT_EQ(at(b, 88), 2);     // 低い画面では細くしない
}

TEST(FigureFrame, TableFollowsTheViewAngle) {
    const Figure f = probe();
    FigurePose pose;
    sample_pose(f, -1, 0, pose);
    std::vector<std::uint8_t> b(96);
    const auto value = [&](float yaw) {
        const FigureFrame r = begin_frame(f, camera(yaw));
        fill_values(f, f.draws[0], r, b.data());
        apply_tables(f, pose, r, {b.data()});
        return at(b, 92);
    };
    EXPECT_NEAR(value(0), 0, 1e-3);
    EXPECT_NEAR(value(45), 4.5f, 1e-3);
    EXPECT_NEAR(value(-90), -9, 1e-3);
    EXPECT_NEAR(value(130), 9, 1e-3);  // 端より先は端の値
}

TEST(FigureFrame, ExportedCameraIsOptional) {
    Figure f = probe();
    Mat4 v, p;
    EXPECT_FALSE(figure_camera(f, 0.6f, v, p));
    f.camera.valid = true;
    f.camera.perspective = true;
    f.camera.yaw = 30;
    ASSERT_TRUE(figure_camera(f, 0.6f, v, p));
    const Vec3 c = transform_point(v, f.camera.at);
    EXPECT_NEAR(c[2], -f.camera.distance, 1e-4);
    EXPECT_NEAR(-p[5], 2 * 50.0f / 24.0f, 1e-4);  // 50 mm、 高さ 24 mm のセンサー
}
