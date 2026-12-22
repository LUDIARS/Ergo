// The IShotEncoder of _ui (§6.3, §17.2): marks burnt into a small frame, compared with a golden image
// (tests/live_review/data/burn_marks.golden.ppm, ±2 per channel), and the JPEG it encodes.
// To renew the golden, delete the file and run once: it is written from the current output and the test fails.
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>

#include "ergo/live_review/shot_encoder.h"

#ifndef ERGO_LIVE_REVIEW_TEST_DATA
#define ERGO_LIVE_REVIEW_TEST_DATA "tests/live_review/data"
#endif
#include "gtest/gtest.h"

using namespace ergo::live_review;

namespace {

const std::string kGolden = std::string(ERGO_LIVE_REVIEW_TEST_DATA) + "/burn_marks.golden.ppm";

Image gray(int w, int h) {
    Image img;
    img.width  = w;
    img.height = h;
    img.rgba.assign(static_cast<std::size_t>(w) * h * 4, 0);
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
        img.rgba[i] = img.rgba[i + 1] = img.rgba[i + 2] = 96;
        img.rgba[i + 3] = 0;  // a GL read-back may carry no alpha: the burner treats the frame as opaque
    }
    return img;
}

ShotMarks sample_marks() {
    ShotMarks marks;
    ShotMark select;
    select.number = 1;
    select.kind   = AnnotationKind::Select;
    select.rect   = NormRect{1000, 1500, 3000, 2500};
    marks.marks.push_back(select);
    ShotMark pen;
    pen.number  = 2;
    pen.kind    = AnnotationKind::Pen;
    pen.strokes = {{5000, 6000, 7000, 8000, 9000, 6000}};
    marks.marks.push_back(pen);
    ShotMark layout;
    layout.number  = 3;
    layout.kind    = AnnotationKind::Layout;
    layout.rect    = NormRect{500, 7000, 2000, 2000};
    layout.to_rect = NormRect{2500, 7000, 2000, 2000};
    marks.marks.push_back(layout);
    return marks;
}

/// Binary PPM (P6), RGB.
std::string to_ppm(const Image& img) {
    std::ostringstream out;
    out << "P6\n" << img.width << " " << img.height << "\n255\n";
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
        out.put(static_cast<char>(img.rgba[i]));
        out.put(static_cast<char>(img.rgba[i + 1]));
        out.put(static_cast<char>(img.rgba[i + 2]));
    }
    return out.str();
}

bool read_ppm(const std::string& path, Image& img) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::string magic;
    int max = 0;
    in >> magic >> img.width >> img.height >> max;
    in.get();
    if (magic != "P6" || max != 255 || img.width <= 0 || img.height <= 0) return false;
    img.rgba.assign(static_cast<std::size_t>(img.width) * img.height * 4, 255);
    for (std::size_t i = 0; i < img.rgba.size(); i += 4) {
        char rgb[3];
        if (!in.read(rgb, 3)) return false;
        img.rgba[i]     = static_cast<std::uint8_t>(rgb[0]);
        img.rgba[i + 1] = static_cast<std::uint8_t>(rgb[1]);
        img.rgba[i + 2] = static_cast<std::uint8_t>(rgb[2]);
    }
    return true;
}

} // namespace

TEST(LiveReviewShotBurn, MatchesTheGolden) {
    const Image burnt = burn_shot_marks(gray(96, 64), sample_marks());
    ASSERT_EQ(burnt.width, 96);
    ASSERT_EQ(burnt.height, 64);
    Image golden;
    if (!read_ppm(kGolden, golden)) {
        std::ofstream(kGolden, std::ios::binary) << to_ppm(burnt);
        std::printf("no golden: written %s from this run\n", kGolden.c_str());
        ASSERT_TRUE(false);
    }
    ASSERT_EQ(golden.width, burnt.width);
    ASSERT_EQ(golden.height, burnt.height);
    int worst = 0;
    for (std::size_t i = 0; i < burnt.rgba.size(); ++i) {
        const int d = std::abs(static_cast<int>(burnt.rgba[i]) - static_cast<int>(golden.rgba[i]));
        worst = d > worst ? d : worst;
    }
    EXPECT_LE(worst, 2);
}

TEST(LiveReviewShotBurn, DrawsTheMarksAndKeepsTheRest) {
    const Image burnt = burn_shot_marks(gray(96, 64), sample_marks());
    auto px = [&](int x, int y) { return &burnt.rgba[(static_cast<std::size_t>(y) * 96 + x) * 4]; };
    // Untouched corner: the frame as it was, opaque.
    EXPECT_EQ(px(94, 2)[0], 96);
    EXPECT_EQ(px(94, 2)[3], 255);
    // The selection frame's left edge (x = 9.6) is red.
    const std::uint8_t* edge = px(10, 25);
    EXPECT_TRUE(edge[0] > 150 && edge[1] < 120);
    // Inside the selection, away from the badge: unchanged.
    EXPECT_EQ(px(25, 22)[0], 96);
}

TEST(LiveReviewShotBurn, BottomUpFramesComeOutTopDown) {
    Image frame = gray(4, 2);
    frame.rgba[0] = 200;  // first stored row = the bottom row
    frame.bottom_up = true;
    const Image burnt = burn_shot_marks(frame, ShotMarks{});
    EXPECT_EQ(burnt.rgba[(4 * 1 + 0) * 4], 200);
    EXPECT_EQ(burnt.rgba[0], 96);
}

TEST(LiveReviewShotBurn, EncodesJpeg) {
    auto encoder = make_jpeg_shot_encoder();
    const auto bytes = encoder->encode(gray(64, 48), sample_marks());
    ASSERT_TRUE(bytes.has_value());
    ASSERT_TRUE(bytes->size() > 4);
    EXPECT_EQ((*bytes)[0], 0xFF);
    EXPECT_EQ((*bytes)[1], 0xD8);
    EXPECT_EQ((*bytes)[2], 0xFF);
    EXPECT_EQ((*bytes)[bytes->size() - 2], 0xFF);
    EXPECT_EQ((*bytes)[bytes->size() - 1], 0xD9);
    EXPECT_FALSE(encode_jpeg(Image{}, 80).has_value());
    EXPECT_FALSE(encoder->encode(Image{}, ShotMarks{}).has_value());
}
