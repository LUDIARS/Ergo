# ergo_figure 仕様

## 概要

`ergo_figure` は、 **見た目ごと書き出されたモデル** (`.ergofig`。 `.fig` も同じ) を読み、 動いているゲームの
画面に出すモジュール。 ファイルは形・骨・動き・画像に加えて、 **塗りの式 (Vulkan の GLSL) と
その値** を持つ。 Ergo の側は式の意味を知らず、 光・カメラ・時間のように毎フレーム変わる値だけを
入れ替えて描く。

見た目を決める道具と同じ式が動くので、 値を読み替えて近い絵を作るやり方と違い、 塗りの種類が
増えても Ergo に手を入れずに同じ絵が出る。 ファイルを書き出し直すと、 ゲームを止めずに入れ替わる。

| ターゲット | 役割 | ビルド条件 |
|---|---|---|
| `ergo_figure` | 読み込み、 動き、 値の組み立て、 ファイルの見張り、 式の組み立て (`glslc`) | 常時 (Vulkan 不要) |
| `ergo_figure_render` | `FigureRenderer` (Vulkan で描く)、 `FigureLayer` (`ergo_render` に重ねる) | 実描画の経路があるとき |

見本は `examples/figure_stage/`。

## カテゴリ

システム

## 所属ドメイン

描画

## 依存

- `ergo_common` (JSON、 環境変数)、 `ergo_io`
- `ergo_figure_render` のみ: `ergo_render`、 Pictor、 Vulkan 1.1
- 実行時: 初めて見る式を組み立てるときだけ `glslc` (`ERGO_GLSLC`、 `VULKAN_SDK`、 `PATH` の順に探す)。
  組み立てた物は `shader_cache` に残り、 次からは要らない。 配布物にはこのフォルダを入れる
- テスト: mini-gtest (`ergo_gtest_main`)

## 使い方

```cpp
ergo::figure::FigureLayerConfig config;
config.shader_cache = "figure_cache";
config.host_depth   = true;                       // pass に奥行きがあるとき
ergo::figure::FigureLayer hero(config);
hero.watch("exports", "hero");                    // 名前が hero で始まる、 いちばん新しい .ergofig か .fig
hero.on_message = [](const std::string& m, bool error) { /* ログへ */ };
composer.add_pass(pass, {&stage, &hero}, clears);
composer.set_pre_pass_hook(0, &ergo::figure::FigureLayer::prepare_hook, &hero);
...
hero.play("walk");
hero.set_placement(matrix);                       // 置き場所
hero.set_light(ergo::figure::Vec3{0.3f, 1, 0.5f}); // 省くと、 ファイルの光 (カメラに付いて回る)
hero.set_control("blink", 1);                     // 名前で動かす所 (下の節)。 無い名前は何も起こさない
```

### 名前で動かす所 (まばたき、 目線、 口の形など)

骨では動かない所を、 名前と強さで動かす。 何があるかはファイルが決め、 `control_names(*hero.figure())` で
読める。 強さは毎フレーム変えてよく、 モデルを入れ替えても残る。 仕組みは 2 つ (`figure_controls.h`):

- **値** (`controls`): 塗りの値に、 強さに応じた分を足す。 見る角度の表の後に足すので、 表とぶつからない。
- **形** (`shapes`): 画像の決まった四角と、 いくつかの値を、 名前ごとの画に差し替える。 強さの合計が開きで、
  1 を越えた分は名前どうしの分け方にだけ効く。 名前の間と開きの間はなめらかに混ざるが、 閉じた元の画と
  開いた画は混ぜずに切り替える (線の画と輪郭の画の中間には、 どちらの線も残らないため)。

例えば口の動きの重みは、 その名前へそのまま渡せばよい。 閉じる子音の重みは渡さなくてよい (合計が小さくなり、
元の画に戻る)。 `ergo_figure` だけを使うゲームは、 `apply_tables` の後に `apply_controls` を呼び、
`shape_mix` の答えが変わったときだけ `blend_shapes` の画で画像を書き換える。

## 描き方

1. 影の絵 (奥行きだけ、 既定 2048 四方) を描く。
2. 体を、 自分の描き先 (RGBA 8 bit、 4x MSAA、 D32) に描く。 色は画面の色 (sRGB) のまま混ぜる。
3. ホストの pass の中で 1 枚の絵として重ねる。 `host_depth` なら奥行きも書き、 ゲームの物と
   前後が合う。 描き先が `_SRGB` の形式なら、 ここで線形に戻す。

影の範囲は、 モデルの置き場所のまわり 2 m 四方 (ファイルの値)。 影は自分にだけ落ち、 ゲームの物には
落ちない。 半透明だけの画素 (体の外にはみ出したレンズなど) は、 `host_depth` のとき背景に隠れる。

## ファイルの形式 (版 1)

数はすべて little endian。

| 場所 | 中身 |
|---|---|
| 0 | `EFIG` |
| 4 | uint32 版 (1) |
| 8 | uint32 目次の長さ、 uint32 中身の長さ |
| 16 | 目次 (UTF-8 の JSON、 4 の倍数まで空白で埋める) |
| 続き | 中身。 目次の場所の数字はここからのバイト数で、 4 の倍数 |

単位は m と秒、 角度は度。 右手系で Y が上、 正面は +Z。 行列は column-major。

| 目次の項目 | 内容 |
|---|---|
| `bones` | `name`、 `parent` (自分より前の番号か -1)、 `t` `q` `s`、 親の無い骨の置き場所 `root` |
| `skins` | 使う骨の番号 `bones` と、 逆行列の場所 `inv` |
| `images` | `w` `h` `at` (RGBA)、 `srgb` `mip` `near` `wrap` |
| `programs` | 式 `vert` `frag` (場所と長さ)、 値の塊の大きさ `size`、 毎フレーム入れる値 `sys` (`[名前, 場所, 個数]`)、 画像の種類 `images`、 頂点の値 `inputs`。 あれば OpenGL 向けの同じ式 `gles` (`vert` `frag` と、 絵の名前 `images`) |
| `geoms` | 頂点の数 `verts`、 `attrs` (名前 → `[場所, 型, 個数]`、 型は `f32 u8 s8 u16 s16`)、 `index` (`[場所, 2 か 4, 個数]`) |
| `draws` | 描く順の並び。 `program` `geom` `skin` `values` `images` `cull` `blend` `write` `test` `twice` `ground`、 影 `shadow` (`cull` `dens`)、 画面の高さに合わせる値 `px` |
| `tables` | 見る角度 (`view`) か光の向き (`light`) で変わる値の表 |
| `controls` | 名前で動かす値。 `name`、 受け取る範囲 `min` `max`、 折れ線 `curve` (`[渡した強さ, 使う強さ]`、 省くとそのまま)、 行き先 `to` (`[描く物, [値の場所]]`)、 強さ 1 あたりの増え方 `at` (float、 行き先の順) |
| `shapes` | 名前で変える形。 `group`、 `image`、 四角 `rects` (`[x, y, 幅, 高さ]`)、 開き始め `from`、 行き先 `to`、 画 `keys` (`name`、 開き `open`、 四角の順に詰めた RGBA `pixels`、 元の値からの差 `values`)。 同じ名前で開きの違う画を並べてよい |
| `clips` | 動き。 等間隔のコマで、 動く骨だけを持つ (回転 int16 x 4、 位置 float x 3) |
| `light` `camera` | 光の向きと影の範囲、 書き出した時のカメラ (平行か、 焦点距離とセンサーの遠近) |
| `skipped` | 書き出す側が入れなかった物の名前 |
| `settings` | 書き出した時の設定の控え。 読まない |

式の決まり: `set=0` の `binding=0` が値の塊 (std140)、 `1` が骨の行列 (std430 の `mat4[]`)、 `2` から
画像。 `sys` の名前は `model modelView projection view normal eye ortho bind bindInverse target light
lightView shadow pixel time`。 `projection` と `shadow` は Y が上・奥行き -1〜1 で渡り、 Vulkan の
向きへは式の最後で直す。

`gles` の式 (GLSL ES 3.00、 WebGL2 と OpenGL 3.3 でも動く) は、 Vulkan を使わないゲームのための物。 `ergo_figure` だけを
使い、 描くところはゲームの側で書く。 値の塊は同じ並びの uniform ブロック `FgValues` (std140)、 骨の行列は横 4・縦 骨の数の
RGBA32F の絵 `fgBones`、 画像は名前でつなぐ。 `projection` と `shadow` は、 直さずそのまま使える向き。
`begin_frame` に渡すカメラは Ergo の約束 (Y が下、 奥行き 0〜1) のまま。

### 名前の終わり

`.ergofig` と `.fig` は同じ物。 ブラウザの保存には決まった名前の終わりしか通さない物があり、 その時は `.fig` を使う。
`.fig` は別のソフトも使うので、 フォルダを見張るときは先頭の `EFIG` で見分ける。 違う物は選ばず、 1 度だけ
`on_message` で理由を知らせる (新しくても、 自分たちのファイルを隠さない)。

### 読むときの決まり

- 中身は信用しない。 範囲の外を指す場所、 無い番号、 途中で切れたファイルは、 理由を付けて失敗する。
- 失敗したら今の見た目のまま続け、 `on_message` と `message()` で知らせる。
- 知らない項目と値は失敗にせず、 名前を `Figure::unknown` に残して知らせる。
- 版が上がったファイルは読まない。 読めるのは版 1 だけ。

## 変数

- 載せているモデルの GPU の物 (形・画像・値・骨・影の絵)。 入れ替えは丸ごと行う
- 式と描き方ごとのパイプライン。 モデルを入れ替えても、 同じ式なら使い回す
- 見張っているファイルの大きさと時刻、 読み込み中の仕事

## 作業

### 入力

ファイル、 動きの名前、 置き場所、 光の向き、 `FrameContext` (カメラと dt)。

### 出力

ゲームの pass への重ね描き、 入れ替えや失敗の知らせ。

### タスク

- `update`: 一定の間隔でファイルを見て、 変わっていれば別のスレッドで読み込みと式の組み立てをする。
  済んだら、 描画のスレッドで GPU に載せて入れ替える (このときだけ GPU の手が空くのを待つ)
- `prepare_hook`: pass の外で、 姿勢と値を組んで影と体を描く
- `record`: pass の中で重ねる

### プラットフォーム別タスク

Android / iOS では `glslc` を起動できないので、 `shader_cache` を一緒に配る。

## テスト

- すべての項目が読める。 知らない項目は名前が残り、 読み込みは止まらない
- どの長さで切れても、 範囲の外を指していても、 落ちずに失敗し、 前の物が残る
- 動きの折り返しと止まり方、 置き場所
- 光がカメラに付いて回る、 ゲームの光に替えられる、 輪郭線が画面の高さに合う、 表の端
- 書いている途中のファイルを渡さない、 いちばん新しい物を選ぶ、 `.fig` も読む、 別のソフトの `.fig` は飛ばして知らせる
- 残した式だけで動く、 `glslc` が無いときの知らせ、 同じ式を 2 度組み立てない
