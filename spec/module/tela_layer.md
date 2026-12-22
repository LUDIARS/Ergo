# ergo_tela_layer モジュール定義

## 概要

Tela の `tela::Runtime` を、Tela の GPU 描画 (`tela::GpuRenderer`) で `ergo_render` の `FrameComposer` の
1 レイヤーとして描く (`ergo::tela_layer::TelaLayer`、`IRenderLayer` の実装)。

もとは Studio の窓 (`src/studio/tela/`) の中にあった。ライブレビューのオーバーレイ
(`ergo_live_review_overlay`、[live_review.md](../feature/module/live_review.md)) も同じ描き方を使うので、
独立したモジュールに移した。Studio は古い名前 `ergo::studio::tela_shell::TelaLayer` を別名として残す
(`include/ergo/studio/tela/tela_layer.h`)。

## カテゴリ

UI

## 所属ドメイン

`rendering`

## 必要なデータ

- ホストが持つ `tela::Runtime` (レイヤーより長く生きる)。
- TrueType のフォント (`.ttf` / `.ttc`) のパス。同梱しない。
- Pictor の `ui_widget.vert.spv` / `ui_widget.frag.spv` があるディレクトリ。

## 依存

- `ergo_render` (`IRenderLayer` / `RenderContext`)、Pictor (`VulkanContext`)、Tela (`Tela::Gpu`、C++20)
- 作るのは `ERGO_BUILD_TELA_LAYER` (既定 ON) で、`Tela::Gpu`・`ergo_render` の実描画経路・Pictor・GLFW が
  揃うときだけ。揃わなければ STATUS を出して作らない
- テスト: mini-gtest (`ergo_gtest_main`)

## 変数

| 名前 | 既定 | 意味 |
|---|---|---|
| `set_prepare_each_frame(bool)` | true | true: 毎フレーム `prepare` する (Studio の窓)。false: `request_prepare()` が呼ばれたフレームと、出現のアニメーション中だけ |
| `request_prepare()` | — | 次の `update` で 1 回 `prepare` する。描画器を作り直したとき (パスの作り直し) も自動で立つ |
| `reveal(region, reduced)` / `advance(seconds)` | — | Studio の出現アニメーション (領域を背景色で覆って薄くしていく) |

## 作業

### 入力

- `initialize(RenderContext&)`: `ctx.vk` が無ければ `error()` に理由を入れ、以後は何もしない。
- `set_render_pass(VkRenderPass)`: 描画器を作り直す (スワップチェーンの作り直しに追従)。作れなければ
  `error()` に理由 (例外の文言) を入れる。Tela の文字の測り方を runtime に渡す。

### 出力

- `update`: 上の規則で `GpuRenderer::prepare` を呼び、変わったかを `changed()` で返す。
- `record`: 描画器があればコマンドを積む。
- `shutdown`: 描画器を捨てる (2 回呼んでもよい。デストラクタも呼ぶ)。

### タスク

- ライブレビューのオーバーレイは `set_prepare_each_frame(false)` にし、UI の版の番号か大きさが変わった
  フレームだけ `request_prepare()` する (EG-LR-8: 変わらないフレームは描き直さない)。

## テスト

`test_tela_layer` (GPU を使わない範囲): Vulkan が無いと理由を出し、どのフレームの呼び出しも何もしない。
初期化前は何も変わらない。GPU での描画は Studio の窓とライブレビューのデモで人が見る。
