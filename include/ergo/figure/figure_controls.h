#pragma once
/// ergo_figure — ゲームが名前で動かす所 (まばたき、 目線、 口の形など)。
///
/// 何が動くかはファイルが決める。 読む側は名前と強さだけを渡す:
///
///   FigureWeights w;
///   w["blink"] = 1;  w["mouth_a"] = 0.6f;
///   apply_tables(figure, pose, frame, blocks);
///   apply_controls(figure, w, blocks);              // 表の後に足す
///   blend_shapes(figure, figure.shapes[0], shape_mix(figure.shapes[0], w), pixels);
///
/// ファイルに無い名前は、 何も起こさない。 動かす所の無いファイルは今までと同じ絵になる。

#include "ergo/figure/figure_file.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ergo::figure {

/// 名前 → 強さ。 無い名前は 0。
using FigureWeights = std::map<std::string, float>;

/// 混ぜる画 1 枚分。 `key` は `FigureShapes::keys` の番号。
struct FigureShapeMix {
    std::uint32_t key    = 0;
    float         weight = 0;
    bool operator==(const FigureShapeMix& o) const { return key == o.key && weight == o.weight; }
    bool operator!=(const FigureShapeMix& o) const { return !(*this == o); }
};

/// ファイルが持つ名前の一覧。 値の物、 形の物の順。
std::vector<std::string> control_names(const Figure& figure);

/// 強さから、 どの画をどれだけ混ぜるかを決める。 空なら元の画のまま。 足すと必ず 1 になる。
///
/// 強さの合計が形の開き。 `FigureShapes::from` に届くまでは元の画で、 そこから先は、 名前どうしと、
/// 同じ名前の開きの違う画どうしをなめらかに混ぜる。 元の画とは混ぜない: 線だけの閉じた形と、 輪郭の
/// ある開いた形の、 距離の中間には、 どちらの線も残らないため。
std::vector<FigureShapeMix> shape_mix(const FigureShapes& shapes, const FigureWeights& weights);

/// 値の分を `blocks[描く物の番号]` に足す。 `apply_tables` の後に呼ぶ。
void apply_controls(const Figure& figure, const FigureWeights& weights, const std::vector<std::uint8_t*>& blocks);

/// 画の分。 `shapes.rects` の順に、 四角ごとの RGBA (上の行から) を詰めて `out` に入れる。
/// `mix` が空なら元の画。
void blend_shapes(const Figure& figure, const FigureShapes& shapes, const std::vector<FigureShapeMix>& mix, std::vector<std::uint8_t>& out);

}  // namespace ergo::figure
