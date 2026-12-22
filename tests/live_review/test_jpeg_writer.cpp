// The baseline JPEG writer of _ui (§6.3): the segments it writes, their tables and sizes, the byte stuffing of
// the entropy-coded data and the inputs it refuses. A round trip through a full decoder is not part of the
// suite (no decoder is linked); the PR records the one made by hand.
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "jpeg_tables.h"
#include "jpeg_writer.h"
#include "gtest/gtest.h"

using namespace ergo::live_review;

namespace {

using Bytes = std::vector<std::uint8_t>;

Bytes gradient(int w, int h) {
    Bytes rgba(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const std::size_t p = (static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4;
            rgba[p + 0] = static_cast<std::uint8_t>(x * 255 / (w > 1 ? w - 1 : 1));
            rgba[p + 1] = static_cast<std::uint8_t>(y * 255 / (h > 1 ? h - 1 : 1));
            rgba[p + 2] = static_cast<std::uint8_t>((x * 7 + y * 13) & 0xFF);
            rgba[p + 3] = 255;
        }
    }
    return rgba;
}

/// The marker segments before SOS (marker → payload) and the entropy-coded bytes after it.
struct Parsed {
    std::map<int, Bytes> segments;
    Bytes                scan;
    bool                 ok = false;
};

Parsed parse(const Bytes& b) {
    Parsed out;
    if (b.size() < 4 || b[0] != 0xFF || b[1] != 0xD8) return out;
    std::size_t i = 2;
    while (i + 4 <= b.size()) {
        if (b[i] != 0xFF) return out;
        const int         marker = b[i + 1];
        const std::size_t len    = (static_cast<std::size_t>(b[i + 2]) << 8) | b[i + 3];
        if (len < 2 || i + 2 + len > b.size()) return out;
        out.segments[marker] = Bytes(b.begin() + static_cast<std::ptrdiff_t>(i + 4),
                                     b.begin() + static_cast<std::ptrdiff_t>(i + 2 + len));
        i += 2 + len;
        if (marker == 0xDA) break;
    }
    if (b.size() < i + 2 || b[b.size() - 2] != 0xFF || b[b.size() - 1] != 0xD9) return out;
    out.scan = Bytes(b.begin() + static_cast<std::ptrdiff_t>(i), b.end() - 2);
    out.ok   = true;
    return out;
}

} // namespace

TEST(LiveReviewJpegWriter, WritesTheBaselineSegments) {
    const auto bytes = jpeg::encode_baseline(21, 13, gradient(21, 13), 80);
    ASSERT_TRUE(bytes.has_value());
    const Parsed p = parse(*bytes);
    ASSERT_TRUE(p.ok);
    for (int marker : {0xE0, 0xDB, 0xC0, 0xC4, 0xDA}) EXPECT_EQ(p.segments.count(marker), 1u);
    const Bytes& sof = p.segments.at(0xC0);
    ASSERT_EQ(sof.size(), 15u);
    EXPECT_EQ(sof[0], 8);                        // precision
    EXPECT_EQ((sof[1] << 8) | sof[2], 13);       // height
    EXPECT_EQ((sof[3] << 8) | sof[4], 21);       // width
    EXPECT_EQ(sof[5], 3);                        // components, none subsampled
    for (int c = 0; c < 3; ++c) EXPECT_EQ(sof[static_cast<std::size_t>(7 + c * 3)], 0x11);
    EXPECT_EQ(p.segments.at(0xC4).size(), static_cast<std::size_t>(2 * (17 + 12) + 2 * (17 + 162)));
    EXPECT_FALSE(p.scan.empty());
}

TEST(LiveReviewJpegWriter, Quality50WritesTheAnnexKTables) {
    const auto bytes = jpeg::encode_baseline(8, 8, gradient(8, 8), 50);
    ASSERT_TRUE(bytes.has_value());
    const Parsed p = parse(*bytes);
    ASSERT_TRUE(p.ok);
    const Bytes& dqt = p.segments.at(0xDB);
    ASSERT_EQ(dqt.size(), 130u);
    EXPECT_EQ(dqt[0], 0x00);
    EXPECT_EQ(dqt[65], 0x01);
    for (std::size_t i = 0; i < 64; ++i) {
        EXPECT_EQ(dqt[1 + i], jpeg::kLumaQuant[jpeg::kZigzag[i]]);
        EXPECT_EQ(dqt[66 + i], jpeg::kChromaQuant[jpeg::kZigzag[i]]);
    }
}

TEST(LiveReviewJpegWriter, StuffsEveryFFInTheScan) {
    const auto bytes = jpeg::encode_baseline(96, 64, gradient(96, 64), 100);
    ASSERT_TRUE(bytes.has_value());
    const Parsed p = parse(*bytes);
    ASSERT_TRUE(p.ok);
    for (std::size_t i = 0; i + 1 < p.scan.size(); ++i) {
        if (p.scan[i] == 0xFF) EXPECT_EQ(p.scan[i + 1], 0x00);
    }
    EXPECT_NE(p.scan.back(), 0xFF);
}

TEST(LiveReviewJpegWriter, LowerQualityIsSmallerAndFlatIsTiny) {
    const Bytes image = gradient(128, 96);
    const auto high = jpeg::encode_baseline(128, 96, image, 95);
    const auto low  = jpeg::encode_baseline(128, 96, image, 20);
    ASSERT_TRUE(high.has_value() && low.has_value());
    EXPECT_LT(low->size(), high->size());

    const Bytes flat(static_cast<std::size_t>(128) * 96 * 4, 128);
    const auto  tiny = jpeg::encode_baseline(128, 96, flat, 95);
    ASSERT_TRUE(tiny.has_value());
    EXPECT_LT(tiny->size(), 1024u);  // headers (~620 bytes) and a DC + EOB per block
}

TEST(LiveReviewJpegWriter, ClampsQualityAndRefusesBadInput) {
    EXPECT_TRUE(jpeg::encode_baseline(3, 3, gradient(3, 3), 0).has_value());
    EXPECT_TRUE(jpeg::encode_baseline(3, 3, gradient(3, 3), 1000).has_value());
    EXPECT_FALSE(jpeg::encode_baseline(0, 3, Bytes{}, 80).has_value());
    EXPECT_FALSE(jpeg::encode_baseline(3, 3, Bytes(10, 0), 80).has_value());
    EXPECT_FALSE(jpeg::encode_baseline(65536, 1, Bytes(static_cast<std::size_t>(65536) * 4, 0), 80).has_value());
}
