#pragma once
/// ergo_figure — 動きのファイル内の秒 → 骨の行列。

#include "ergo/figure/figure_file.h"

#include <vector>

namespace ergo::figure {

/// 骨ごとの、 モデルの中での行列。
struct FigurePose {
    std::vector<Mat4> bones;
};

/// `clip` (-1 = 書き出した時の姿勢) の `seconds` の姿勢を作る。 繰り返す動きは折り返し、
/// 1 回だけの動きは最後の姿勢で止まる。
void sample_pose(const Figure& figure, int clip, float seconds, FigurePose& out);

/// 頂点を動かす行列 (骨の行列 x 元の姿勢の逆)。 `placement` はモデルの置き場所。
void skin_matrices(const Figure& figure, const FigureSkin& skin, const FigurePose& pose, const Mat4& placement,
                   std::vector<Mat4>& out);

}  // namespace ergo::figure
