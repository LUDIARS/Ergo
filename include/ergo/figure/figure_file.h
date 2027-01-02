#pragma once
/// ergo_figure — 見た目ごと書き出されたモデル (.ergofig) の読み込み。
///
/// ファイルは、 形・骨・動き・画像に加えて、 塗りの式 (Vulkan の GLSL) とその値を持つ。
/// 読む側は式の意味を知らない。 光やカメラのように毎フレーム変わる値だけを、 名前
/// (`FigureValue`) で受け取って入れ替える。 形式は spec/feature/module/figure.md。
///
/// 中身は信用せずに読む: 範囲の外を指す場所、 無い番号、 読めない JSON は、 理由を
/// 付けて失敗する。 知らない項目は失敗にせず、 `Figure::unknown` に名前を残す。

#include "ergo/figure/figure_math.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace ergo::figure {

/// 毎フレーム、 読む側が入れる値。
enum class FigureValue : std::uint8_t {
    Model, ModelView, Projection, View, Normal, Eye, Ortho, Bind, BindInverse,
    Target, Light, LightView, Shadow, Pixel, Time,
};

struct FigureSlot {
    FigureValue   value  = FigureValue::Model;
    std::uint32_t offset = 0;  ///< 値の塊の中の場所 (バイト)
    std::uint32_t count  = 0;  ///< 数の個数 (vec2 と vec4 のどちらで受けるか、 など)
};

struct FigureInput {
    std::string   name;
    std::uint32_t components = 4;
};

/// 同じ式の、 OpenGL 向け (GLSL ES 3.00)。 Vulkan を使わないゲームが、 読み込みと値の
/// 組み立てだけを使うときの物。 値の塊は同じ並びの uniform ブロック `FgValues`、 骨の行列は
/// 横 4・縦 骨の数の RGBA32F の絵 `fgBones`、 画像は名前でつなぐ。
struct FigureGles {
    std::string              vertex, fragment;
    std::vector<std::string> images;  ///< FigureProgram::images と同じ並びの、 絵の名前
};

struct FigureProgram {
    std::string              vertex;
    std::string              fragment;
    std::uint32_t            block_size = 0;
    std::vector<FigureSlot>  slots;
    std::vector<bool>        images;  ///< 画像ごと。 true = 影の絵
    std::vector<FigureInput> inputs;
    std::optional<FigureGles> gles;   ///< ファイルに入っているときだけ
};

enum class FigureFormat : std::uint8_t { F32, U8Norm, S8Norm, U16Norm, S16Norm };

struct FigureAttribute {
    std::string   name;
    std::uint32_t offset     = 0;  ///< bin の中の場所
    FigureFormat  format     = FigureFormat::F32;
    std::uint32_t components = 0;
    std::uint32_t stride() const;
};

struct FigureGeometry {
    std::uint32_t                vertices = 0;
    std::vector<FigureAttribute> attributes;
    std::uint32_t                index_offset = 0;
    std::uint32_t                index_size   = 2;  ///< 2 か 4 バイト
    std::uint32_t                index_count  = 0;
    const FigureAttribute*       find(const std::string& name) const;
};

struct FigureImage {
    std::uint32_t width = 0, height = 0, offset = 0;  ///< RGBA 8 bit、 上の行から
    bool          srgb = false, mipmaps = false, nearest = false, repeat = false;
    float         anisotropy = 1.0f;
};

enum class FigureCull : std::uint8_t { None, Front, Back };

struct FigureScaled {
    std::uint32_t offset = 0;
    float         value  = 0;  ///< 画面の高さ 900 画素のときの値
};

struct FigureDraw {
    std::string                name;
    std::uint32_t              program = 0, geometry = 0;
    int                        skin = -1;
    std::uint32_t              first_index = 0, index_count = 0;
    std::uint32_t              values_offset = 0;
    Mat4                       model = mat4_identity();
    std::vector<int>           images;  ///< 画像の番号。 -1 = 白、 -2 = 影の絵
    FigureCull                 cull = FigureCull::Back;
    bool                       blend = false, depth_write = true, depth_test = true, two_sided_twice = false;
    bool                       ground = false;  ///< 足元の影など、 体ではない物
    bool                       casts_shadow = false;
    FigureCull                 shadow_cull = FigureCull::Front;
    float                      shadow_density = 1.0f;
    std::vector<FigureScaled>  scaled;  ///< 画面の高さに合わせて変える値 (輪郭線の太さ)
};

struct FigureBone {
    std::string name;
    int         parent = -1;
    Vec3        translation{0, 0, 0};
    Quat        rotation{0, 0, 0, 1};
    Vec3        scale{1, 1, 1};
    Mat4        root = mat4_identity();  ///< 親の無い骨だけが使う、 置き場所
};

struct FigureSkin {
    std::vector<std::uint32_t> bones;
    std::uint32_t              inverse_offset = 0;  ///< 骨ごとの逆行列 (float16 個ずつ)
};

struct FigureClip {
    std::string                name;
    float                      seconds = 0;
    bool                       loop    = true;
    std::uint32_t              frames  = 1;
    std::vector<std::uint32_t> rotation_bones, position_bones;
    std::uint32_t              rotation_offset = 0;  ///< int16 x 4、 骨 → コマの順
    std::uint32_t              position_offset = 0;  ///< float x 3
};

/// 値の行き先。 描く物の番号と、 その値の塊の中の場所 (float)。
struct FigureTarget {
    std::uint32_t              draw = 0;
    std::vector<std::uint32_t> offsets;
};

/// 見る角度や光の向きで変わる値の表。 縦横とも等間隔で、 間は直線でつなぐ。
struct FigureTable {
    enum class Axis : std::uint8_t { View, Light };
    using Target = FigureTarget;
    Axis                axis = Axis::View;
    int                 bone = -1;  ///< View のとき、 角度を測る骨
    float               x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    std::uint32_t       nx = 1, ny = 1, width = 0, offset = 0;
    std::vector<Target> targets;
};

/// ゲームが名前で動かす値 (まばたき、 目線など)。 強さ 1 あたりの増え方を足す。
struct FigureControl {
    std::string                       name;
    float                             low = 0, high = 1;  ///< 受け取る強さの範囲
    std::vector<std::array<float, 2>> curve;       ///< [渡した強さ, 使う強さ] の折れ線。 空ならそのまま
    std::vector<FigureTarget>         targets;
    std::uint32_t                     offset = 0;  ///< float を targets の順に
};

struct FigureRect {
    std::uint32_t x = 0, y = 0, width = 0, height = 0;
};

struct FigureShapeKey {
    std::string   name;
    float         open = 1;           ///< この画の開き (0 より大きく 1 まで)
    std::uint32_t pixels_offset = 0;  ///< 四角の順に詰めた RGBA
    std::uint32_t values_offset = 0;  ///< 元の値からの差。 float を targets の順に
};

/// 画像の一部を差し替えて変える形 (口など)。
struct FigureShapes {
    std::string                 group;
    std::uint32_t               image = 0;
    float                       from  = 0;  ///< 強さの合計がこれより小さければ、 元の画のまま
    std::vector<FigureRect>     rects;
    std::vector<FigureTarget>   targets;
    std::vector<FigureShapeKey> keys;
    std::size_t bytes() const {
        std::size_t n = 0;
        for (const FigureRect& r : rects) n += std::size_t(r.width) * r.height * 4;
        return n;
    }
};

struct FigureLight {
    float yaw = 34, pitch = 36;  ///< 度。 yaw は右が +
    bool  follow_camera = true;
    Vec3  target{0, 0.8f, 0};
    float distance = 4;
    float box[6]   = {-1, 1, -1, 1, 0.5f, 8};  ///< 左 右 下 上 手前 奥
    std::uint32_t map_size = 2048;
};

/// 書き出した時のカメラ。 無ければ `valid == false`。
struct FigureCamera {
    bool  valid = false, perspective = false;
    Vec3  at{0, 0.8f, 0};
    float yaw = 0, pitch = 0, roll = 0;  ///< 度
    float span = 1.7f;                   ///< 見えている高さ [m] (at の所)
    float focal_length = 50, sensor_x = 36, sensor_y = 24, distance = 3.5f, shift_x = 0, shift_y = 0;  ///< mm と m
    std::string gate_fit = "vertical";
};

struct Figure {
    std::string                  name, tool;
    std::vector<FigureBone>      bones;  ///< 親は必ず子より前
    std::vector<FigureSkin>      skins;
    std::vector<FigureImage>     images;
    std::vector<FigureProgram>   programs;
    std::vector<FigureGeometry>  geometries;
    std::vector<FigureDraw>      draws;  ///< 描く順
    std::vector<FigureTable>     tables;
    std::vector<FigureClip>      clips;
    std::vector<FigureControl>   controls;  ///< 無いファイルもある
    std::vector<FigureShapes>    shapes;    ///< 同じ
    FigureLight                  light;
    FigureCamera                 camera;
    std::vector<std::string>     skipped;  ///< 書き出す側が入れなかった物 (背景など)
    std::vector<std::string>     unknown;  ///< 読む側が知らなかった項目
    std::vector<std::uint8_t>    bin;      ///< 形・値・画像・動きの中身

    int find_clip(const std::string& name) const;  ///< 無ければ -1
};

/// メモリ上のファイルを読む。 失敗したら false で、 `error` に理由、 `out` は変えない。
bool parse_figure(const std::uint8_t* data, std::size_t size, Figure& out, std::string& error);
/// ファイルから読む。
bool load_figure(const std::string& path, Figure& out, std::string& error);

}  // namespace ergo::figure
