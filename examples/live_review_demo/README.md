# live_review_demo

ライブレビュー ([spec/feature/module/live_review.md](../../spec/feature/module/live_review.md)) を窓で試すホスト。
`ergo_world_time`・`ergo_input` (`InputSystemGate`)・`ergo_live_review_overlay`・`ergo_live_review_ui_kit` を
つないでいる。画面には `ergo_ui_kit` の HUD と、ワールド時間で回り矢印キーで動く四角がある。

## ビルド

Tela (隣の checkout か `ERGO_TELA_SOURCE_DIR`)・Pictor・Vulkan SDK (glslc) が要る。clang-cl + Ninja の例:

```bat
cmake -S . -B build/lr -G Ninja -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DERGO_MODULE_SET=mechanics -DERGO_PACKAGES=pictor -DERGO_BUILD_TESTS=ON ^
  -DERGO_BUILD_UI_KIT=ON -DERGO_BUILD_RENDER=ON -DERGO_BUILD_TELA_LAYER=ON -DERGO_BUILD_EXAMPLES=ON
cmake --build build/lr --target ergo_example_live_review_demo
```

提出を Praeforma に送るには `ERGO_BUILD_HTTP=ON` (curl) も要る。無ければ提出は未送信の保管 (outbox) に残る。

## 窓を開かない自己検査

```bat
build\lr\examples\ergo_example_live_review_demo.exe --check
```

窓・GPU・サーバを使わずに、窓と同じつなぎ方で次を確かめる (ctest の `example_live_review_demo_check`):

- 赤入れモードで `ergo_input` が遮断され、ワールド時間が止まる。出ると戻る。
- 配置のツールで `hud/hp_bar` をドラッグすると、HUD の部品がすぐ動く。配置の指摘ができ、Pf の要素 ID
  (`attrs.pfId`) と、動かす前と後のアプリの座標を持つ。
- 赤入れを出ても試し置きは残り、破棄で元に戻る。

## 設定 (環境変数)

URL・プロジェクト・トークンはコードに書かない。

| 変数 | 意味 |
|---|---|
| `PRAEFORMA_URL` | Praeforma の URL (Praeforma のカタログの値) |
| `LIVE_REVIEW_DEMO_PROJECT` | Praeforma のプロジェクト ID |
| `LIVE_REVIEW_DEMO_TOKEN` | 任意のトークン (保存もログ出力もしない) |
| `LIVE_REVIEW_DEMO_LAYOUT_ID` | Praeforma のシーン (レイアウト) の ID。配置の指摘をこのシーンに結ぶ |
| `LIVE_REVIEW_DEMO_FRAME_ID` | シーンの中のフレームの ID (任意) |
| `LIVE_REVIEW_DEMO_PF_IDS` | HUD の部品 → シーンの要素 ID。`hud/hp_bar=<要素ID>,minimap=<要素ID>` の形 |
| `LIVE_REVIEW_DEMO_FONT` | UI のフォント (`.ttf` / `.ttc`)。無ければ Windows のフォントから日本語のものを探す |
| `LIVE_REVIEW_DEMO_STORAGE` | 未送信の保管の場所 (既定は一時ディレクトリの `ergo_live_review_demo`) |

## 受け入れ 10 / 11 を人が確かめる手順

1. Praeforma に 16:9 のフレームを持つシーンを用意し、HUD の部品に当たる要素を置く。部品の ID は
   `hud`・`hud/hp_bar`・`hud/mp_bar`・`minimap`・`menu_button` (デモの画面は 1280×720)。
2. 上の環境変数でプロジェクト・シーン・部品と要素の対応を渡して、デモを起動する。
3. ツールバーの「修正」で赤入れモードに入る (四角が止まり、矢印キーがゲームに届かない)。
4. 配置のツールで HUD の部品を選び、本体をドラッグして動かす (つまみで大きさ、矢印キーで 1 px、Shift で 10 px)。
   部品はその場で動く。
5. 「修正を提出」で送る。Praeforma の仕様修正タスクに配置の指摘が付き、「シーンに反映」でシーンの要素の位置が
   動かした位置になる。
