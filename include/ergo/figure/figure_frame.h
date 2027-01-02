#pragma once
/// ergo_figure — 1 フレーム分の光とカメラから、 描く物ごとの値の塊を組む。

#include "ergo/figure/figure_file.h"
#include "ergo/figure/figure_pose.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace ergo::figure {

/// カメラと置き場所。 `projection` は Ergo の約束 (Vulkan: Y が下、 奥行き 0〜1)。
struct FigureView {
    Mat4          view       = mat4_identity();
    Mat4          projection = mat4_identity();
    Mat4          placement  = mat4_identity();  ///< モデルの置き場所 (拡大は縦横奥で同じに)
    std::uint32_t width = 1, height = 1;
    float         pixel_scale = 1;  ///< 網点などの目の大きさの倍率 (高 DPI の画面で 2 など)
    float         time = 0;
    /// 光の来る向き (ワールド)。 無ければファイルの設定どおり、 カメラに付いて回る。
    std::optional<Vec3> light;
};

/// 描く前に 1 度だけ求める値。
struct FigureFrame {
    Mat4 view, projection;    ///< projection は式が期待する向き (Y が上、 奥行き -1〜1)
    Mat4 placement;
    Vec3 eye{0, 0, 0};
    Vec3 light{0, 1, 0};      ///< ワールド
    Vec3 light_view{0, 1, 0};
    Mat4 shadow_projection;   ///< ワールド → 影の絵 (Y が上、 奥行き -1〜1)
    Mat4 shadow_lookup;       ///< ワールド → 影の絵の座標 (0〜1)
    bool orthographic = false;
    std::uint32_t width = 1, height = 1;
    float pixel_scale = 1, time = 0, line_scale = 1;
};

FigureFrame begin_frame(const Figure& figure, const FigureView& view);

/// 描く物 1 つの値の塊を `out` (block_size バイト) に組む。 表の分は含まない。
void fill_values(const Figure& figure, const FigureDraw& draw, const FigureFrame& frame, std::uint8_t* out);

/// 見る角度と光の向きの表を引いて、 `blocks[描く物の番号]` に書き込む。
void apply_tables(const Figure& figure, const FigurePose& pose, const FigureFrame& frame, const std::vector<std::uint8_t*>& blocks);

/// 書き出した時のカメラを、 この画面の縦横比で作る。 `figure.camera.valid` でなければ false。
bool figure_camera(const Figure& figure, float aspect, Mat4& view, Mat4& projection);

}  // namespace ergo::figure
