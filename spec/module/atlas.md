# ergo_atlas モジュール定義

## 概要・目的

近・中・遠のモデルのうち、特に遠景の静的ビル・店舗・小物を、
画像の意味と描画条件を保持して少数のバッチにまとめる。
モデル作成元には依存しない。Ergo は正規化されたメッシュと画像を受け取り、
オフラインの CPU 処理でアトラス、材質表、結合メッシュを生成する。
Pictor の描画オーケストレーションは変更しない。

- カテゴリ: システム
- 所属ドメイン: rendering
- 状態: preview（CPU 構築とファイル契約を実装・検証。GPU 接続は未実装）
- ビルド: `ERGO_BUILD_ATLAS=ON`（full 既定 ON、mechanics 既定 OFF）
- 依存: C++17、既存 ergo_common JSON codec（Lorica）

## 入出力と責務

| 層 | 責務 |
|---|---|
| 生成元 / インポータ | 原本の読取り。LOD と空間 partition ごとに、static、triangulated、座標・法線変換済みメッシュを作る。模様は画像、UV、頂点カラーまたは材質へ正規化。動的・スキン・特殊材質は分離する |
| ergo_atlas | 妥当性検査、意味別テクスチャ重複除去、独立 mip・padding、材質表、互換メッシュ結合、元 ID/範囲、境界、集計 |
| Ergo Studio asset_import（preview） | 正規化入力のローカル POST と成果物返却。直接モデル変換・差分再構築 UI は後続 |
| Pictor（後続） | 材質番号、ページ・tile 情報を GPU へ送る、パス別描画、culling、透過整列、実 draw/time 計測 |

元ファイルや入力配列を変更しない。容量超過・無効 ID・重複 ID・誤った参照・
不正な属性・三角形を拒否し、部分的な成功出力は返さない。
入力は一つの LOD レベルを想定する。同一 LOD を再生成する際は同じ asset ID と
primitive ID を維持する。LOD が同一バッチに混在しないよう呼出元が partition を分離する。

## アトラスとサンプリング契約

1. ID の辞書順。semantic、wrap U/V、寸法、RGBA8 全バイトが同じ場合のみ重複と判定。
2. BaseColor と Emission は RGB sRGB、alpha は linear。MetallicRoughness と
   Normal は linear。semantic ごとにページを分ける。同じ色であっても意味や
   wrap が異なるものは共有しない。画像無し材質は表の scalar/factor を使う。
3. 元の画像から各 mip を独立に生成する。2×2 の有効ピクセル平均、奇数端は
   有効なサンプルだけを平均。sRGB は linear 化、法線は平均後正規化。
   元画像 L0 はビット保持。
4. 各 mip の矩形の周囲に設定値分の padding を作る。clamp / repeat / mirror に
   従って隣接ピクセルをコピーする。意味別ページへの first-fit shelf 配置は固定順。
   ページは使用矩形まで切詰める。
5. UV は変更しない。シェーダ側で元 UV を wrap した後、個別 mip の tile に
   remap し、当該ページの L0 をサンプルする。ページ全体の自動 mip 生成や
   atlas UV 全体の repeat は禁止（他タイル混入を防ぐ）。
6. mip 選択は元 UV derivative / 元画像寸法から計算し、必要なら隣接 2 mip を
   linear-space に手動 blend。CPU reference sampler は明示された mip の bilinear。

現状は RGBA8、単一 UV、三角形、4 semantic に限定。MR のチャンネル意味は
インポータと Pictor が合意する（RGBA をそのまま保持）。アルファ mask coverage の
自動維持、異方性フィルタ、法線の GPU tangent basis、HDR emission テクスチャ、
複雑な procedural shader は未定義。材質 factor や頂点色の積算は描画側で行う。

## バッチ・レンダリング最適化

キーは (partition, pipeline, Alpha, double-sided, independent ID)。
互換の static opaque はビルの模様や小物種類が異なっても、材質表を索引に
同一メッシュへ連結する。材質番号は primitive 内で一定、各頂点に付与。
Alpha mask は opaque と分ける。Alpha blend は必ず asset/primitive 単位で
分離する。花・装飾・順序依存 surface などは明示的に independent を指定する。
動くもの、描画順や depth 状態の異なるものは partition / pipeline / independent
により分離し、連結対象を誤認させない。

1 batch = 1 draw の**候補**であり、実際の draw 数は renderer の bind 上限と
material indexing、pass 構成に依存する。複数ページの束縛ができるデバイスなら
partition ごとの opaque 1 draw を目指す。できなければページ組ごとに分割する。
全域を 1 巨大メッシュに固定せず、視錐台カリング効果を保てる partition を定義。
影・depth・postprocess は別パスであり「ほぼ1パス」の数から混同しない。

インデックスは連結開始の位置を加算するのみ。元頂点、三角形数、法線、UV、
頂点カラーは保持される。asset/primitive/material ID と offset/count で逆参照。
安定した文字列 ID が永続識別子であり、出力の整数番号は同一 build 内の索引。
入力順が変わっても同一結果。asset 集合が変われば索引は変わり得るので、
永続 ID としては使用しない。

## API

```cpp
#include <ergo/atlas/atlas.h>
ergo::atlas::Input source; // from trusted importer, no disk I/O in this module
// source.textures / materials / assets を設定
ergo::atlas::Options options;
options.max_page_edge = 1024;
options.padding = 2;
auto result = ergo::atlas::build(source, options);
if (!result) {
    // result.error / result.detail、output は空
} else {
    // result.output.pages, bindings, materials, assets, batches
    // 各ページの RGBA8 と tile table を downstream へ
}
```

ページ数、ページ割当 texel 上限を設定可能。上限は crop 前の割当 pixel 数であり、
実ピークは crop や入力コピーを含む。画像内容比較の最悪計算量は二乗。
大量入力でボトルネックになれば content hash index + 完全一致検査に移行する。
現行は下記の正規化ファイル契約を含む。SHA-256 manifest と大規模 streaming は次段で追加する。

新規独立 CLI は作らない（Ergo Studio の plugin に統合する方針）。
テスト実行コマンド:

```sh
cmake -S . -B build-atlas -DERGO_MODULE_SET=mechanics -DERGO_BUILD_ATLAS=ON -DERGO_BUILD_TESTS=ON
cmake --build build-atlas --target test_atlas
ctest --test-dir build-atlas -R '^test_atlas$' --output-on-failure
```

## 合格条件・段階

| 項目 | CPU preview | 実描画統合時の追加検証 |
|---|---|---|
| 幾何と素材 | 元三角形数・頂点属性・ID・範囲保持、不正データ拒否 | 原本と合成結果の同一カメラ比較、法線・透過順 |
| アトラス | 意味別分離、重複除去、全 mip と境界に色漏れなし | 同一シーンの近・中・遠、発光・透明・mask、夜景・昼景 |
| バッチ | 互換 opaque を一つの候補へ連結、非互換分離 | 実 Pictor draw 数・pass 数、GPU 時間、VRAM、転送サイズ |
| 再現 | 入力列順を変えた場合も同一ページと索引 | 永続パッケージの SHA-256 と差分出力、確定した toolchain/設定 |
| 原本保全 | const 入力 | 原本と出力ディレクトリ分離、保存前後 hash |

CPU のテストに独立の人工 fixture を使用。実 Blender/Pictor の画像差、GPU draw 数、
本番データの処理時間、サイズ削減率はこのモジュールの試験だけでは確定しない。


## 正規化ファイル契約・オフライン実行

`ergo/atlas/package.h` の `build_package_file(input, new_output_dir, options)` は
入力を最大16 MiBで読み、構築が通ったときだけ新規ディレクトリに成果物を作る。
既存ディレクトリ、モデル、原本を上書きしない。出力先は呼出元が排他的に管理する。
`manifest.json` は画像の後に一時名から rename する。
呼出元は manifest の完全な JSON 内容が読める場合に限り完了とする。

入力は `ergo-atlas-input/1` JSON。形式は以下の最小例（実アセットは任意数の三角形で指定）。
すべての pixel は top-origin RGBA8 の hex、UV もこの向きで正規化する。
4つの texture ID は BaseColor/Emission/MetallicRoughness/Normal の順で、欠落は空文字。
材質の残りのプロパティは C++ API と同じ既定値を採用する。
ID、partition、primitive、pipeline は文字列。画像は幅高さと厳密一致、属性数、
索引、float の有限性、色域、材質参照、上限を検査する。共通JSONパーサの
明示オプションで重複キー、不正な数表現、未エスケープ制御文字を拒否する。

```json
{
  "schema": "ergo-atlas-input/1",
  "textures": [{"id":"wall","semantic":"baseColor","width":1,"height":1,
    "wrapU":"repeat","wrapV":"repeat","rgba8":"aa9988ff"}],
  "materials": [{"id":"opaque","pipeline":"static", "textures":["wall","","",""]}],
  "assets": [{"id":"building1","partition":"cell1","primitives":[{
    "id":"front","material":"opaque","vertices":[
    {"position":[0,0,0],"normal":[0,0,1],"uv":[0,0],"color":[1,1,1,1]},
    {"position":[1,0,0],"normal":[0,0,1],"uv":[1,0],"color":[1,1,1,1]},
    {"position":[0,1,0],"normal":[0,0,1],"uv":[0,1],"color":[1,1,1,1]}],
    "indices":[0,1,2]}]}]
}
```

C++ オフライン API:
```cpp
#include <ergo/atlas/package.h>
auto result = ergo::atlas::build_package_file("input.json", "new-atlas-output");
if (!result) { /* result.error */ }
```

出力 `manifest.json` は `ergo-atlas-output/1`。pages の画像ファイル名・寸法・semantic、
bindings の wrap と mip tile、materials の値と索引、assets の元 ID、batches の
頂点・索引・分離条件・範囲・境界・集計を格納する。列挙値は C++ API の数値順。
各 `page-<i>.tga` は標準非圧縮 TrueColor TGA (BGRA8、top-left origin、alpha8)。
semantic が BaseColor(0)/Emission(1) なら RGB sRGB、MR(2)/Normal(3) なら linear。
wrap は Clamp(0)/Repeat(1)/Mirror(2)、alpha は Opaque(0)/Mask(1)/Blend(2)。
JSON の値は round-trip を意図するが、JSON と TGA は GPU ネイティブフォーマットではない。

Studio の asset_import 有効時にローカル POST `/asset_import/api/atlas` で同じ
バイト列を返す。既存 POST mutation guard を通し、remote gate は明示拒否し、
2 MiB 入力・最大512px×8ページのプレビューに限定する。`ergo-atlas-package/1`
の各 file に filename と hex があり、ディスク変更は行わない。
既存の Pictor glTF/GLB/OBJ importer がモデルを読めることは確認したが、
完全な sampler/texture/vertex 色変換契約は未確認。直接変換と GPU 消費は未実装。
