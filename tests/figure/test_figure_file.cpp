#include "gtest/gtest.h"

#include "ergo/figure/figure_file.h"
#include "synthetic_figure.h"

#include <algorithm>

using namespace ergo::figure;
using figure_test::with;

namespace {

bool reads(const std::vector<std::uint8_t>& bytes, std::string* why = nullptr) {
    Figure f;
    std::string error;
    const bool ok = parse_figure(bytes.data(), bytes.size(), f, error);
    if (why) *why = error;
    return ok;
}

}  // namespace

TEST(FigureFile, ReadsEveryPart) {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    ASSERT_TRUE(parse_figure(bytes.data(), bytes.size(), f, error));
    EXPECT_EQ(f.name, "probe");
    ASSERT_EQ(f.bones.size(), 2u);
    EXPECT_EQ(f.bones[1].parent, 0);
    ASSERT_EQ(f.programs.size(), 1u);
    EXPECT_EQ(f.programs[0].fragment, std::string(figure_test::kFragment));
    ASSERT_EQ(f.draws.size(), 1u);
    EXPECT_TRUE(f.draws[0].casts_shadow);
    EXPECT_FLOAT_EQ(f.draws[0].shadow_density, 0.5f);
    EXPECT_EQ(f.draws[0].index_count, 3u);
    EXPECT_EQ(f.find_clip("bend"), 0);
    EXPECT_EQ(f.find_clip("fly"), -1);
    EXPECT_FALSE(f.camera.valid);
    ASSERT_EQ(f.skipped.size(), 1u);
}

TEST(FigureFile, OpenGlProgramsAreOptional) {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    ASSERT_TRUE(parse_figure(bytes.data(), bytes.size(), f, error));
    ASSERT_TRUE(f.programs[0].gles.has_value());
    EXPECT_EQ(f.programs[0].gles->fragment, std::string(figure_test::kFragment).substr(0, 12));
    const auto without = with("\"gles\"", "\"gl__\"");
    ASSERT_TRUE(parse_figure(without.data(), without.size(), f, error));
    EXPECT_FALSE(f.programs[0].gles.has_value());
    EXPECT_FALSE(reads(with(",12],\"images\":[]", ",12],\"images\":[\"a\"]")));  // 数が合わない
}

TEST(FigureFile, UnknownItemsAreListedNotFatal) {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    ASSERT_TRUE(parse_figure(bytes.data(), bytes.size(), f, error));
    const auto has = [&](const std::string& s) { return std::find(f.unknown.begin(), f.unknown.end(), s) != f.unknown.end(); };
    EXPECT_TRUE(has("項目 weather"));
    EXPECT_TRUE(has("値 wind"));
    EXPECT_EQ(f.unknown.size(), 2u);
}

TEST(FigureFile, CutFilesFailAtEveryLength) {
    const auto bytes = figure_test::make_file();
    for (std::size_t n = 0; n < bytes.size(); n += 7) EXPECT_FALSE(reads({bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(n)}));
}

TEST(FigureFile, FailureKeepsThePreviousFigure) {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    ASSERT_TRUE(parse_figure(bytes.data(), bytes.size(), f, error));
    EXPECT_FALSE(parse_figure(bytes.data(), bytes.size() / 2, f, error));
    EXPECT_FALSE(error.empty());
    EXPECT_EQ(f.name, "probe");
    EXPECT_EQ(f.draws.size(), 1u);
}

TEST(FigureFile, RefusesNumbersThatPointOutside) {
    std::string why;
    EXPECT_FALSE(reads(with("\"values\":", "\"values\":99999996,\"was\":"), &why));
    EXPECT_FALSE(why.empty());
    EXPECT_FALSE(reads(with("\"program\":0", "\"program\":1")));
    EXPECT_FALSE(reads(with("\"geom\":0", "\"geom\":7")));
    EXPECT_FALSE(reads(with("\"skin\":0", "\"skin\":3")));
    EXPECT_FALSE(reads(with("\"parent\":0", "\"parent\":1")));       // 自分より後ろの親
    EXPECT_FALSE(reads(with("\"bones\":[0,1]", "\"bones\":[0,9]")));
    EXPECT_FALSE(reads(with("\"bones\":[0,1]", "\"bones\":[0]")));    // 頂点が 2 本目を指している
    EXPECT_FALSE(reads(with("[[88,2]]", "[[96,2]]")));
    EXPECT_FALSE(reads(with("[\"target\",80,2]", "[\"target\",92,2]")));
    EXPECT_FALSE(reads(with("[\"target\",80,2]", "[\"model\",64,16]")));
    EXPECT_FALSE(reads(with("[[0,[92]]]", "[[0,[92,96]]]")));
    EXPECT_FALSE(reads(with("\"frames\":2", "\"frames\":900000")));
    EXPECT_FALSE(reads(with("\"verts\":3", "\"verts\":2")));          // 面が無い頂点を指す
    EXPECT_FALSE(reads(with("\"size\":96", "\"size\":1000000")));
    EXPECT_FALSE(reads(with("\"f32\",3]", "\"u8\",3]")));           // 3 つ組の整数
    EXPECT_FALSE(reads(with("\"verts\":3", "\"verts\":-3")));
    EXPECT_FALSE(reads(with("\"verts\":3", "\"verts\":1e99")));
}

TEST(FigureFile, SaysWhichVersionItCannotRead) {
    auto p = figure_test::make_parts();
    p.version = 9;
    std::string why;
    EXPECT_FALSE(reads(figure_test::pack(p), &why));
    EXPECT_NE(why.find("9"), std::string::npos);
}
