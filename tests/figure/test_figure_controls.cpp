#include "gtest/gtest.h"

#include "ergo/figure/figure_controls.h"
#include "synthetic_figure.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cmath>

using namespace ergo::figure;
using figure_test::num;
using figure_test::put;

namespace {

/// 4x2 の画像と、 まばたき・目線・口を足した物。 口は 2 つの名前に、 開き 0.4 と 1 の 2 枚ずつ。
figure_test::Parts parts() {
    figure_test::Parts p = figure_test::make_parts();
    auto& b = p.bin;
    std::vector<std::uint8_t> image(4 * 2 * 4);
    for (std::size_t i = 0; i < image.size(); ++i) image[i] = static_cast<std::uint8_t>(i);
    const auto at = put(b, image);
    const auto one = put(b, std::vector<float>{1}), two = put(b, std::vector<float>{-2, 4});
    std::string keys;
    const char*        names[] = {"a", "o"};
    const std::uint8_t tones[2][2] = {{40, 100}, {60, 200}};
    for (int n = 0; n < 2; ++n)
        for (int k = 0; k < 2; ++k) {
            const auto px = put(b, std::vector<std::uint8_t>(3 * 4, tones[n][k]));  // 四角 2 つ分 (2 + 1 画素)
            const auto v  = put(b, std::vector<float>{static_cast<float>(tones[n][k])});
            keys += std::string(keys.empty() ? "" : ",") + "{\"name\":\"" + names[n] + "\",\"open\":" + (k ? "1" : "0.4") + ",\"pixels\":" + num(px) + ",\"values\":" + num(v) + "}";
        }
    const auto swap = [&](const std::string& from, const std::string& to) { p.json.replace(p.json.find(from), from.size(), to); };
    swap("\"images\":[],\"programs\"", "\"images\":[{\"w\":4,\"h\":2,\"at\":" + num(at) + "}],"
         "\"controls\":[{\"name\":\"blink\",\"min\":0,\"max\":1,\"curve\":[[0,0],[0.5,0.25],[0.75,1],[1,1]],\"to\":[[0,[64]]],\"at\":" + num(one) + "},"
         "{\"name\":\"gaze\",\"min\":-1,\"max\":1,\"to\":[[0,[68,92]]],\"at\":" + num(two) + "}],"
         "\"shapes\":[{\"group\":\"mouth\",\"image\":0,\"from\":0.2,\"rects\":[[1,0,2,1],[3,1,1,1]],\"to\":[[0,[72]]],\"keys\":[" + keys + "]}],\"programs\"");
    return p;
}

bool reads(const figure_test::Parts& p, Figure& f, std::string& error) {
    const auto bytes = figure_test::pack(p);
    return parse_figure(bytes.data(), bytes.size(), f, error);
}

Figure probe() {
    Figure f;
    std::string error;
    const bool read = reads(parts(), f, error);
    if (!read) std::printf("%s\n", error.c_str());
    return f;
}

float value(const Figure& f, const FigureWeights& w, std::size_t offset) {
    std::vector<std::uint8_t> block(f.programs[0].block_size);
    std::memcpy(block.data(), f.bin.data() + f.draws[0].values_offset, block.size());
    apply_controls(f, w, {block.data()});
    float v;
    std::memcpy(&v, block.data() + offset, 4);
    return v;
}

std::vector<std::uint8_t> picture(const Figure& f, const FigureWeights& w) {
    std::vector<std::uint8_t> out;
    blend_shapes(f, f.shapes[0], shape_mix(f.shapes[0], w), out);
    return out;
}

}  // namespace

TEST(FigureControls, NamesComeFromTheFile) {
    EXPECT_EQ(control_names(probe()), (std::vector<std::string>{"blink", "gaze", "a", "o"}));
}

TEST(FigureControls, FilesWithoutControlsStayTheSame) {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    ASSERT_TRUE(parse_figure(bytes.data(), bytes.size(), f, error));
    EXPECT_TRUE(f.controls.empty());
    EXPECT_TRUE(f.shapes.empty());
    EXPECT_TRUE(control_names(f).empty());
    EXPECT_EQ(value(f, {{"blink", 1.0f}, {"a", 1.0f}}, 64), 0.25f);
}

TEST(FigureControls, ValuesFollowTheCurveAndTheLimits) {
    const Figure f = probe();
    EXPECT_EQ(value(f, {}, 64), 0.25f);
    EXPECT_NEAR(value(f, {{"blink", 0.25f}}, 64), 0.25f + 0.125f, 1e-6);
    EXPECT_NEAR(value(f, {{"blink", 0.9f}}, 64), 1.25f, 1e-6);
    EXPECT_NEAR(value(f, {{"blink", 7.0f}}, 64), 1.25f, 1e-6);
    EXPECT_NEAR(value(f, {{"blink", std::nanf("")}}, 64), 0.25f, 1e-6);
    EXPECT_NEAR(value(f, {{"gaze", -0.5f}}, 68), 0.5f + 1, 1e-6);
    EXPECT_NEAR(value(f, {{"gaze", -0.5f}}, 92), -2, 1e-6);
    EXPECT_EQ(value(f, {{"無い名前", 1.0f}}, 64), 0.25f);
}

TEST(FigureControls, ShutShapesKeepTheirOwnPicture) {
    const Figure f = probe();
    ASSERT_EQ(f.shapes.size(), 1u);
    const std::vector<std::uint8_t> shut = {4, 5, 6, 7, 8, 9, 10, 11, 28, 29, 30, 31};  // 画像から切り出した四角 2 つ
    EXPECT_EQ(picture(f, {}), shut);
    EXPECT_EQ(picture(f, {{"a", 0.1f}, {"o", 0.05f}}), shut);
    EXPECT_EQ(value(f, {{"a", 0.1f}}, 72), 0.75f);
    // 開き始めは、 閉じた画と混ぜずに、 いちばん小さい開きの画になる
    EXPECT_EQ(picture(f, {{"a", 0.2f}}), std::vector<std::uint8_t>(12, 40));
}

TEST(FigureControls, OpenShapesBlendSmoothly) {
    const Figure f = probe();
    EXPECT_EQ(picture(f, {{"a", 1.0f}}), std::vector<std::uint8_t>(12, 100));
    EXPECT_EQ(picture(f, {{"a", 0.7f}})[0], 70);
    EXPECT_EQ(picture(f, {{"a", 0.5f}, {"o", 0.5f}})[0], 150);
    EXPECT_EQ(picture(f, {{"a", 3.0f}, {"o", 1.0f}})[0], 125);  // 合計が 1 を越えたら、 分け方だけを使う
    EXPECT_NEAR(value(f, {{"a", 0.5f}, {"o", 0.5f}}, 72), 0.75f + 150, 1e-3);
    for (const FigureWeights& w : std::vector<FigureWeights>{{{"a", 0.3f}}, {{"a", 0.33f}, {"o", 0.41f}}, {{"a", 9.0f}, {"o", 0.01f}}, {{"a", -1.0f}, {"o", 0.6f}}}) {
        float sum = 0;
        for (const FigureShapeMix& m : shape_mix(f.shapes[0], w)) sum += m.weight;
        EXPECT_NEAR(sum, 1, 1e-5);
    }
}

TEST(FigureControls, BadPlacesFail) {
    const std::pair<const char*, const char*> cases[] = {
        {"[1,0,2,1]", "[3,0,2,1]"}, {"[1,0,2,1]", "[1,0,0,1]"}, {"[1,0,2,1]", "[4294967295,0,2,1]"}, {"[3,1,1,1]", "[3,2,1,1]"}, {"[3,1,1,1]", "[3,1,1]"},
        {"\"image\":0", "\"image\":1"}, {"\"w\":4,\"h\":2", "\"w\":4,\"h\":2,\"mip\":1"}, {"[[0,[72]]]", "[[0,[96]]]"}, {"[[0,[72]]]", "[[1,[72]]]"},
        {"\"open\":0.4", "\"open\":0"}, {"\"name\":\"a\"", "\"name\":\"\""}, {"\"pixels\":", "\"pixels\":99999996,\"x\":"}, {"\"values\":", "\"values\":-4,\"x\":"},
        {"[[0,[64]]]", "[[0,[62]]]"}, {"[0.75,1]", "[0.4,1]"}, {"\"min\":-1", "\"min\":2"}, {"\"name\":\"gaze\"", "\"nam\":\"gaze\""}};
    for (const auto& [from, to] : cases) {
        figure_test::Parts p = parts();
        const std::size_t  at = p.json.rfind(from) == std::string::npos ? std::string::npos : p.json.find(from, p.json.find("\"images\":[{"));
        ASSERT_NE(at, std::string::npos);
        p.json.replace(at, std::strlen(from), to);
        Figure f;
        std::string error;
        const bool read = reads(p, f, error);
        if (read) std::printf("%s を %s にしても読めてしまう\n", from, to);
        EXPECT_FALSE(read);
        EXPECT_FALSE(error.empty());
    }
}
