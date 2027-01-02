#include "gtest/gtest.h"

#include "ergo/figure/figure_pose.h"
#include "synthetic_figure.h"

using namespace ergo::figure;

namespace {

Figure probe() {
    const auto bytes = figure_test::make_file();
    Figure f;
    std::string error;
    parse_figure(bytes.data(), bytes.size(), f, error);
    return f;
}

}  // namespace

TEST(FigurePose, RestPoseFollowsTheParents) {
    const Figure f = probe();
    FigurePose p;
    sample_pose(f, -1, 0, p);
    ASSERT_EQ(p.bones.size(), 2u);
    EXPECT_FLOAT_EQ(p.bones[1][13], 1);
}

TEST(FigurePose, OneShotStopsAtTheLastFrame) {
    const Figure f = probe();
    FigurePose half, end, late;
    sample_pose(f, 0, 0.5f, half);
    sample_pose(f, 0, 1, end);
    sample_pose(f, 0, 50, late);
    EXPECT_NEAR(half.bones[1][13], 1.5f, 1e-5);
    EXPECT_NEAR(half.bones[1][0], 0.70710f, 1e-3);  // 45 度
    EXPECT_NEAR(end.bones[1][1], 1, 1e-3);          // 90 度: X が Y を向く
    EXPECT_NEAR(late.bones[1][13], 2, 1e-5);
}

TEST(FigurePose, LoopsWrapAround) {
    Figure f = probe();
    f.clips[0].loop = true;
    FigurePose a, b, c;
    sample_pose(f, 0, 0.25f, a);
    sample_pose(f, 0, 3.25f, b);
    sample_pose(f, 0, -0.75f, c);
    for (int i = 0; i < 16; ++i) {
        EXPECT_NEAR(a.bones[1][i], b.bones[1][i], 1e-5);
        EXPECT_NEAR(a.bones[1][i], c.bones[1][i], 1e-5);
    }
}

TEST(FigurePose, PlacementMovesEverySkinMatrix) {
    const Figure f = probe();
    FigurePose p;
    sample_pose(f, -1, 0, p);
    Mat4 place = mat4_identity();
    place[12] = 5;
    std::vector<Mat4> m;
    skin_matrices(f, f.skins[0], p, place, m);
    ASSERT_EQ(m.size(), 2u);
    EXPECT_FLOAT_EQ(m[0][12], 5);
    EXPECT_FLOAT_EQ(m[1][12], 5);
}
