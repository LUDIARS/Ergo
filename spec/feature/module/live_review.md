# LiveReview モジュール定義 (`ergo_live_review` の core・`_http`・`_ui`・`_surface`・`_input`・`_ui_kit`・`_overlay`)

設計の正本: Praeforma `spec/plan/2026-12-22-live-review.md` (以下「設計」)。この文書は、そのうち
②b (core・`_http`・C の橋・配置の指摘)、②c (`_ui`・`_surface`・`_input`・Tela の配線)、②d (`_overlay`・`_ui_kit`・
`ergo_ui_kit` の矩形の上書き・`ergo_tela_layer`・`examples/live_review_demo`) の範囲を写したもの。
`_ui` 以降は `ergo_live_review` の付随ターゲット (`module_list.yaml` の `extra_targets`) で、同じ
`include/ergo/live_review/` と `tests/live_review/` を使う。

## 概要

動いているアプリをその場で止め、画面に赤ペン・選択・配置の指摘を付け、Praeforma (Pf) へ
「仕様修正タスク」として送る。core は状態と指摘を持ち、本文 `pf-live-review/1` を組み立てて、
未送信の保管 (outbox) から送る。描画・窓・Tela・curl には依存しない (EG-LR-7)。

| ターゲット | 依存 | 役割 | この PR |
|---|---|---|---|
| `ergo_live_review` (core) | `ergo_world_time`・`ergo_common` (jsonm)・`ergo_io`・Threads | 状態・指摘・線の簡約・消しゴムの当たり判定・本文・outbox・設定・C の橋 | ○ |
| `ergo_live_review_http` | core・`ergo_http` (curl) | `ITransport` の実装 (§11) | ○ (`ERGO_BUILD_HTTP` のときだけ) |
| `ergo_live_review_input` | core・`ergo_input` | `InputSystem` に対する `IInputGate` (§5.5) | ○ (`ergo_input` があるとき) |
| `ergo_live_review_ui` | core・Tela (Core と Raster) | `ReviewUi`: ツールバー・赤入れのツール・注釈の入力・入力の受け口、焼き込みと JPEG 化 (`IShotEncoder`)。描画 API なし | ○ (Tela があるとき) |
| `ergo_live_review_surface` | `_ui`・Tela::Pictor (CPU の描画) | UI を CPU で描いた面 (premultiplied BGRA8) と「変わったか」 | ○ (Tela::Pictor があるとき) |
| `ergo_live_review_ui_kit` | core・`ergo_ui_kit` | `ergo_ui_kit` のツリーに対する `IBoundaryProvider` (`UiKitBoundaries`) と `ILayoutEditor` (`UiKitLayoutEditor`) | ②d (`ergo_ui_kit` があるとき) |
| `ergo_live_review_overlay` | `_ui`・`ergo_render`・`ergo_tela_layer`・Pictor・GLFW | `FrameComposer` の上に UI を描く `ReviewOverlay`、パスの間でフレームを読む `OverlayCapture`、`attach_glfw` | ②d (`ergo_tela_layer` と glslc があるとき) |

公開ヘッダーは §5.1 の分け方に合わせ、`_ui` が core の型だけで組めるようにしている:

| ヘッダー | 中身 |
|---|---|
| `ergo/live_review/types.h` | `PointPx` / `RectPx` / `HostRect` / `NormRect` / `Viewport` / `SceneRef` / `Image` |
| `ergo/live_review/annotation.h` | `Annotation` / `Shot` / `TargetRef` / `HostLayout` |
| `ergo/live_review/providers.h` | 供給口 (`IBoundaryProvider` / `IJumpProvider` / `IFrameCapture` / `IShotEncoder` / `IInputGate` / `ILayoutEditor` / `IPauseSource`) |
| `ergo/live_review/transport.h` | `ITransport`・送信先の検査 (`check_endpoint` / `revision_tasks_url`) |
| `ergo/live_review/config.h` | `Config` |
| `ergo/live_review/payload.h` | 本文 `build_payload` と §6.3 / §7 の上限 |
| `ergo/live_review/stroke.h` | 線の簡約 (RDP)・正規化・消しゴムの距離 |
| `ergo/live_review/outbox.h` | 結果の分類表・間隔・`Outbox` |
| `ergo/live_review/task_runner.h` | 送信を流す作業スレッド |
| `ergo/live_review/session.h` | `Session` (メインスレッド専用) |
| `ergo/live_review/bridge.h` / `c_bridge.h` | Web (Emscripten) のホスト向けの C の橋 |
| `ergo/live_review/http_transport.h` | `_http` の `make_http_transport()` |
| `ergo/live_review/ui_events.h` | `_ui` の入力: `PointerEvent` / `KeyEvent` / `Key` / 修飾キーのビット |
| `ergo/live_review/review_ui.h` | `_ui` の `ReviewUi` (`Tool` / `Dock` / `LiveStroke` / `UiOptions`) |
| `ergo/live_review/shot_encoder.h` | `_ui` の `burn_shot_marks` / `encode_jpeg` / `make_jpeg_shot_encoder` |
| `ergo/live_review/surface.h` | `_surface` の `ReviewSurface` / `SurfaceImage` |
| `ergo/live_review/input_gate.h` | `_input` の `InputSystemGate` |

`_ui` / `_surface` の公開ヘッダーは C++17 で Tela の型を出さない (pimpl)。Tela は C++20 なので、Tela を
include する翻訳単位 (`src/live_review_ui/`・`src/live_review_surface/`) だけが Tela の `cxx_std_20` で
コンパイルされ、ホストの翻訳単位は C++17 のままでよい。

## カテゴリ

システム

## 所属ドメイン

observability (`spec/domains/observability.domain.json`)

## 必要なデータ

- `Config` (ホストが渡す): Pf の URL (Pf のカタログ由来の `PRAEFORMA_URL`。コードに書かない)・
  プロジェクト ID・任意のトークン (保存もログ出力もしない)・アプリ名とビルド・`engine`・保存先・
  「修正で自動停止」(既定 ON)・`send_layout` (既定 OFF、§13 の ②b の行)。
- 未送信の保管: `<storage_dir>/outbox/<clientSubmissionId>.json` (本文だけ。トークンは入れない)。
- `Config::font_path`: `_surface` と `_overlay` が UI を描く TrueType (`.ttf` / `.ttc`)。同梱しない。
- `Config::shader_dir`: `_overlay` が使う Pictor の `ui_widget.{vert,frag}.spv`。空なら `RenderContext::shader_dir`。
  ホストが渡す。読めなければ UI を出さない。

## 依存

- `ergo_world_time`: 停止の要求 (`acquire_pause` / `release_pause`)。`IPauseSource` の既定の実装
  `world_time_pause()` がこれを包む。無効版 (token 0) は「このアプリは停止できない」(`can_pause = false`)。
- `ergo_common` (jsonm): `attrs` と Pf の応答の検査 (上限付き)。
- `ergo_io`: outbox のファイル。
- `ergo_input` には依存しない。入力の遮断は `IInputGate` で受ける (`ergo_live_review_input` が `InputSystem` 向けの実装)。
- `_ui`: Tela (Core・Raster)。JPEG は `_ui` の中の書き出し (`src/live_review_ui/jpeg_writer.cpp`) で、画像ライブラリを取り込まない。`_surface`: Tela::Pictor。
  core は Tela に依存しない。

## 変数

| 名前 | 値 | 出典 |
|---|---|---|
| ショット | 1 提出 8 まで (配置のショットを含む) | §6.2 / §6.3 |
| 指摘 | 64 まで | §7 |
| 線 | 1 本 512 点・1 指摘 32 本・1 提出 256 本 / 16384 点。簡約のしきい値 1.5 px | §6.3 |
| 注釈 | 2000 文字、改行以外の制御文字は除く | §7 |
| `target` | `id` / `path` / `label` 各 512 文字、`attrs` は JSON の object で 2 KiB まで (超えたら `{}`) | §7 |
| 画像 | 撮影は長辺 1280 px に縮めて持つ。符号化後 1 枚 1 MiB (超えたら長辺半分で 1 回だけやり直す)、1 提出 4 MiB | §6.3 |
| 撮影待ち | 2 秒で画像なし | §5.2 |
| outbox | 20 件 / 64 MiB。再送の間隔は 5 秒から倍々、上限 1 時間 | §5.3 |
| 送信 | 10 秒、リダイレクトを追わない、応答 64 KiB まで | §11 |

## 設計上の決定

- **停止と入力の遮断は `PauseControl` が持つ**。Session が取った token (`user_pause` / `redline_pause`) だけを離す
  (EG-LR-1)。赤入れに入ると `IInputGate::set_blocked(true)`、出口 (終了・破棄・提出・閉じる・Session の破棄) は
  すべて `exit_redline()` を通り `set_blocked(false)` を呼ぶ (EG-LR-4)。`IInputGate` が無いときは
  `SessionStatus::input_gate_available = false` で、ツールバーが「このアプリは機器の入力を止められません」を出す。
- **ショットの共有**: 停止中に付けた選択・赤ペンは、その停止のあいだ 1 つのショットを共有する (停止の開始ごとに
  新しいショット)。動いているあいだは 1 件ずつ。配置の指摘は別の「配置のショット」を停止のあいだ共有し、
  配置を確定するたびにそのショットだけ撮り直す。配置を確定した後の選択・赤ペンは新しいショットを作る (§6.3)。
- **配置の上書きの鍵 (シーン, target_id)**: `ILayoutEditor` にはシーンの引数が無いので、Session がシーンの
  切り替えで前のシーンの上書きを `revert` し、新しいシーンの上書きを `apply` し直す。上書きは消さない (§17.2)。
  シーンの鍵は `layoutId`、無ければ `frameId`、無ければ名前。
  同じ `target.id` の `layout` を別のシーンでも作ると本文の「同じ `target.id` は 1 件まで」に反するので、
  `LayoutResult::OtherScene` で断る。
- **提出**: 本文を作り (UUID と時刻を固定)、outbox のファイルに書いてから送る (EG-LR-3)。書けた時点で、送った
  指摘を一覧から外し、赤入れモードを出る。`send_layout` が偽なら `layout` の指摘は送らずに残す (上書きも残す)。
  送信先が §11 に合わない、または `ITransport` が無いときは `NotConfigured` で、指摘は消さない。
- **送信**: `ITaskRunner` (既定は作業スレッド 1 本、最初の送信で起動) で `ITransport::post` を呼び、結果は次の
  `tick()` で受け取る (EG-LR-5)。起動時に outbox に残っていた本文は 1 回送る。
- **本文**: 項目の順序を固定した書き出し (`detail::JsonWriter`)。同じ入力は同じバイト列になる。
  ショットは指摘が参照するものだけを `s1`、`s2`… と番号付けし、指摘は `a1`、`a2`… とする。
- **例外を使わない** (EG-LR-7)。ファイル名の変換も例外の出ない経路 (`u8string`) を使う。
- **`Config.enabled` が偽**なら、スレッド・ファイル・停止の要求・入力の遮断のどれも作らない (§11)。

### 不変条件

- **EG-LR-1**: ライブレビューは自分が取った停止の要求だけを離す。
- **EG-LR-2**: 指摘が 0 件なら提出できない (`SubmitResult::NoAnnotations`)。
- **EG-LR-3**: 保存してから送る。送り直しは同じ UUID・同じバイト列。結果の扱いは下の表。
- **EG-LR-4**: 赤入れのあいだ `IInputGate` で遮断し、どの出方でも外す。
- **EG-LR-5**: 送信はフレームを止めない。
- **EG-LR-6**: 赤入れを出ても指摘は消えない。消すのは `discard()` だけ。
- **EG-LR-7**: core と `ergo_world_time` は Vulkan・GLFW・Tela・curl なし、例外なしでビルドできる (Emscripten を含む)。
  `ERGO_MODULE_SET=mechanics` の一覧に `LIVE_REVIEW` がある。
- **EG-LR-9**: 上書きはプロセスの中だけ (core はファイルに書かない)。
- **EG-LR-10**: `apply` が空なら指摘を作らない。
- **EG-LR-11**: 停止中でも `apply` を呼ぶ (Session は停止を見ない)。
- **EG-LR-12**: 1 部品につき `layout` は 1 件。`rect` は最初の位置のまま、`toRect` だけ変わる。元の位置に戻れば消える。

| 応答 | outbox |
|---|---|
| 201 / 200 | 消す |
| 400 / 404 / 409 / 413 とその他の拒否 (リダイレクトを含む) | 「失敗」で残す。自動では送らない (破棄・再送ボタン) |
| 401 / 403 | 「設定待ち」で残す。手動の再送 (`retry_outbox()`) |
| 408 / 429 / 5xx / 時間切れ / 切断 | 5 秒から倍々 (上限 1 時間) で送り直す |

## 作業

### 入力

- ホスト: `set_viewport` / `set_scene` / `add_boundary_provider` / `tick(real_dt)` (実時間)。
- UI (②c の `ReviewUi`): `set_user_paused` / `enter_redline` / `exit_redline` / `discard` / `close` /
  `add_select` / `begin_stroke`・`extend_stroke`・`end_stroke`・`commit_pen` / `erase_at` / `set_note` /
  `apply_layout`・`commit_layout`・`revert_layout`・`revert_all_layouts` / `jump` / `submit` / `retry_outbox` /
  `discard_outbox`。座標はビューポートの論理 px。

### 出力

- `SessionStatus` (停止中・他の要求で停止中・停止できるか・赤入れ・入力を止められるか・撮影待ち・
  試し置き N 件・未送信の件数・最後に登録された ID)。
- `annotations()` / `shots()` / `outbox()`。
- Pf への `POST <url>/api/projects/<id>/revision-tasks` (本文は §7)。

### タスク

1. 停止と赤入れ (`PauseControl`)。
2. 指摘とショット (`ShotBook`、撮影の受け渡しは `CaptureMailbox`)。
3. 配置の上書き (`LayoutBook`)。
4. 本文と画像 (`build_payload`、`encode_shot_images`)。
5. 送信と outbox (`Sender`、`Outbox`)。

### C の橋 (§5.4)

`Bridge` をホストが組み立てて `install_bridge()` し、ブラウザ側のライブラリが `c_bridge.h` の関数を呼ぶ。
JSON は呼び出し側のバッファに書き、入り切らなければ空文字を書いて必要な長さ (NUL を除く) を返す。
座標は CSS px (canvas の左上が原点)。`set_input_capture(ALL)` は `IInputGate::set_blocked(true)` を掛け、
`ALL` 以外にすると外す (Bridge の破棄でも外す)。撮影は `request` → `poll` が 1 → `copy` (上下を直した RGBA8)。
停止の要求は橋が渡した token だけを離す。

### プラットフォーム別タスク

- Emscripten: `EXPORTED_FUNCTIONS` に `_malloc` / `_free` と使う `_ergo_lr_*`、`EXPORTED_RUNTIME_METHODS` に `HEAPU8`。
  `-pthread` では JS 側で `HEAPU8.slice` で写してから使う。Web のホストは Session の送信を使わない
  (UI と送信はブラウザ側)。
- 作業スレッドを使うのは Session の送信だけ。pthread の無い Emscripten の構成では Session の送信を使わない。

## テスト

窓を開かない単体テスト (`tests/live_review/`):

| テスト | 観点 |
|---|---|
| `test_live_review_payload` | 本文の golden (`select` / `pen` / 自由矩形 / 画像、`layout` と `host`)、上限、`attrs` の検査、同じ入力は同じバイト列 |
| `test_live_review_outbox` | 結果の分類表、間隔 (5 秒から倍々・1 時間)、保存してから送る、同じバイト列の再送、20 件 / 64 MiB、起動時の再送 |
| `test_live_review_session` | 自動停止の出し入れ、EG-LR-1、他の要求を離さない、停止できないアプリ、どの出方でも遮断を外す、`IInputGate` が無いときの状態、EG-LR-2・6、赤ペンのまとまり、消しゴム、ショットの共有と上限、撮影の時間切れと「撮影中」、縮小と画像の上限、ジャンプ、無効のとき何も作らない、`ergo_world_time` との結合 |
| `test_live_review_layout` | 同じ部品の 2 回目、元の位置で消える、`apply` が空、動かせない対象、停止中の反映、破棄で全部 `revert`、消しゴム、上書きの鍵 (別のシーン)、配置のショット、`layout` の送信が既定で無効、`host` |
| `test_live_review_c_bridge` | バッファの長さ (ちょうど・1 足りない・長さの問い合わせ)、橋が無いとき、token、`set_input_capture`、CSS 座標、撮影の上下、配置 |
| `test_live_review_stroke` | RDP・点数の上限・正規化・消しゴムの距離・§11 の送信先 |
| `test_live_review_http` | リダイレクトを追わない・10 秒・トークンの見出し・拒否する送信先・応答の上限 (`ERGO_BUILD_HTTP` のときだけ) |
| `test_live_review_input_gate` | `InputSystemGate` の出し入れ (要求は 1 件だけ、他の要求に触らない、破棄で離す)、`Session` の出入りでの遮断 |
| `test_live_review_ui_input` | 入力の受け口 (赤入れ中は全部真・通常時はツールバーの上のポインタだけ、キーと文字は偽)、停止ボタン、`IInputGate` が無いときの 1 行、無効・非表示は何も取らない、提出は指摘があるときだけ、ツールバーの位置と折りたたみ |
| `test_live_review_ui_tools` | ツールの遷移、配置は `ILayoutEditor` があるときだけ、クレバー選択 (内側 → 再クリックとホイールで親へ・自由矩形・Shift・境界なし)、Esc、赤ペンのまとまりと注釈、`live_stroke` で版が進まない、消しゴム、配置のつまみ・本体のドラッグ・矢印キー・元の位置で消える・断られたら作らない・動かせない部品・全部元に戻す |
| `test_live_review_shot_burn` | 焼き込みの golden (`data/burn_marks.golden.ppm`、96×64、±2)、下から上の行の画像、JPEG の先頭と末尾 |
| `test_live_review_surface` | 試しの描画器で: 変わらないフレームは描き直さない、引いている最中の線で描き直さない、大きさの変更・カーソルの点滅で描き直す、描画器の例外と描画器なしで UI を出さない |
| `test_live_review_surface_font` | 本物の Pictor の描画器で: 読めないフォント・空のフォントのパスで UI を出さない (`ergo_live_review_surface` があるときだけ) |
| `test_live_review_ui_kit` | 境界は内側から外側、根を入れない、Text の文言・倍率・`pfId`。配置は部品と子孫を動かして `HostRect` を返す、知らない部品と空の矩形を断る、別のシーンの同じ ID には効かない、境界が上書きに従う |
| `test_live_review_overlay_parts` | 描いている最中の線を点にする (間隔・太さ・色・上限)、取り込みの待ち (2 つの要求が 1 枚を共有・同時に 1 枚・失敗・他のスレッド)、スワップチェーンの画素の並び (BGRA / RGBA → 不透明な RGBA、上から下) |
| `test_live_review_glfw_attach` | `attach_glfw` の callback の受け渡し (前の callback を持って戻す、使わなかった入力だけゲームへ、赤入れ中は何も通さない、ポインタの変換と外す、キーの変換)。GLFW の関数表を差し替えて窓なしで試す |
| `example_live_review_demo_check` | デモの `--check` (窓・GPU・サーバなし): 赤入れで `ergo_input` が遮断されワールド時間が止まる、配置のツールで HUD の部品が動き `pfId` 付きの配置の指摘ができる、出ると戻る、破棄で元に戻る |

`ergo_ui_kit` の矩形の上書きのテストは `test_ui_kit_overrides` ([ui_kit.md](../../module/ui_kit.md))、`TelaLayer` は `test_tela_layer`。

## UI (`ergo_live_review_ui`、②c)

### ReviewUi (§5.2)

`ReviewUi` は `Session` を持ち (ホストの `SessionDeps` をそのまま渡す。`encoder` が空なら自分の JPEG の
`IShotEncoder` を入れる)、Tela の `Runtime` を内側に隠す。描画 API は持たない (描くのは `_surface` / `_overlay`)。

```cpp
void set_viewport(const Viewport&);       // 論理 px と倍率。Tela には px (論理 × 倍率) で渡す
bool on_pointer(const PointerEvent&);     // 真 = ライブレビューが使った。ホストはアプリへ流さない
bool on_key(const KeyEvent&);
bool on_text(std::string_view utf8);      // 確定した文字 (IME の確定を含む)
void tick(float real_dt);                 // Session::tick とカーソルの点滅
std::uint64_t revision() const;           // 見た目が変わるたびに進む (EG-LR-8)
LiveStroke live_stroke() const;           // いま引いている線 (ホストが自分で描く)
```

- **入力の振り分け (EG-LR-4)**: 赤入れモード中は `on_pointer` / `on_key` / `on_text` は全部真 (押した・離した・
  ホイール・副ボタン・キーの離しを含む)。通常時は、ツールバー (`lr.toolbar` のパネルと、その上の操作部品) に
  当たったポインタと、ツールバーで始まったドラッグだけ真。キーと文字は偽。無効 (`Config.enabled` が偽) と
  非表示 (`hide()` の後) は全部偽。
- ツールバーの上のポインタは Tela の部品に渡す。それ以外の赤入れ中のポインタは、いまのツールへ渡す
  (赤ペンと消しゴムのドラッグは `Session` の線の API へ直接)。ツールで始めたドラッグは、離すまでツールが持つ。
- 部品には安定した ID がある (`lr.pause` / `lr.redline` / `lr.exit` / `lr.submit` / `lr.tool.<名>` / `lr.list.<serial>` /
  `lr.note.field` など)。`element_rect(id)` で位置を引ける (テストと、自分でボタンを置きたいホスト向け)。

### ツールバー (§6.1)

| 部品 | 動き |
|---|---|
| 折りたたみ (`lr.collapse`) | 先頭の行 (折りたたみ・再生 / 停止・修正 / 終了) だけにする |
| 再生 / 停止 (`lr.pause`) | `set_user_paused`。停止できないアプリは「停止できません」の文字 |
| 状態 (`lr.state` / `lr.scene`) | 停止中 / 停止中 (他の要求) / 再生中、現在のシーン名 |
| 修正 (`lr.redline`) / 終了 (`lr.exit`) | 赤入れモードへ / から。終了は注釈待ちの指摘を確定してから出る (EG-LR-6) |
| ジャンプ (`lr.jump`) | 移動先の一覧を開く。無ければ「ジャンプ先なし」 |
| 修正で自動停止 (`lr.autopause`) | ON / OFF の切り替え |
| 未送信 N 件 + 再送 (`lr.outbox` / `lr.retry`) | outbox に残りがあるときだけ |
| 試し置き N 件 + 全部元に戻す (`lr.trial` / `lr.revert_all`) | 配置の上書きがあるときだけ (§17.2) |
| 「このアプリは機器の入力を止められません」(`lr.no_gate`) | `IInputGate` が無いとき、通常時も赤入れ中も (§5.5) |
| 修正を提出 (N) (`lr.submit`) | 赤入れ中、指摘が 1 件以上のときだけ (EG-LR-2)。撮影待ちなら「撮影中」 |
| 破棄 (`lr.discard`) | 「本当に破棄」「やめる」の確認を通ったときだけ `Session::discard()` |
| 指摘の一覧 (`lr.list.<serial>` / `lr.list.del.<serial>`) | 番号・種類・注釈。押すと注釈の編集、× で削除 |
| メッセージ (`lr.message`) | 直前の操作が何もしなかった理由 (境界なし・上限・断られた) と提出の結果 |

位置は `Dock` (既定は右上。四隅・上下の中央・左右の中央)。下側に付けるときは、一度並べたツールバーの高さで
位置を決め直す。ドラッグでの吸着と、位置の設定への保存はまだ無い (いまは `set_dock`。②d の範囲に入れず、後の PR で足す)。

### 赤入れのツール (§6.2、§17.2)

| ツール | 操作 |
|---|---|
| 選択 | ポインタの下の一番内側の境界を薄く強調。クリックで選び注釈の入力欄を出す。同じ場所の再クリック・ホイール (奥へ) で親の境界へ、ホイール (手前へ) で内側へ。境界が無い所・Shift を押しながら・4 px を超えるドラッグは自由矩形 (`target: null`)。境界の無い所のクリックは理由を 1 行出す |
| 赤ペン | ドラッグで線。注釈を確定するまでに引いた線は 1 つの指摘。最初の線の後に入力欄を出す |
| 消しゴム | 押してなぞった所の線・選択の枠・配置を `Session::erase_at` (半径 `UiOptions::eraser_radius_px`、既定 8 px) で消す |
| 配置 | `ILayoutEditor` があるときだけ出る。クリックで動かせる境界を選ぶと枠と 8 つのつまみ。本体のドラッグで移動、つまみで大きさ (最小 4 px、反対側の辺は動かない)。動かしているあいだ `apply_layout`、離したら `commit_layout`。矢印キーで 1 px (Shift で 10 px) ずつ `commit_layout`。動かせない部品は理由を 1 行 |

- 注釈の入力欄は指摘の近く (下に入らなければ上) に出す。Enter・確定ボタンで確定 (空でもよい)、Esc・取消で取り消す。
  文字は `on_text` の確定した文字だけを受ける (変換中の文字は OS の IME の窓に出る)。
- 別のツールに替える・別の指摘を始める・提出する・赤入れを終えるときは、注釈待ちの指摘をいまの注釈で確定する。
- **EG-LR-10**: `apply_layout` が空 (断られた) の間は枠を動かさない。離したときに `commit_layout` が断られたら
  (他のシーン・上限を含む)、動かす前の位置に戻す (それまでに確定した配置の指摘があればその位置、無ければ上書きを外す)。
  指摘は作らない。

### 見た目の版 (EG-LR-8)

`ReviewUi` は表示する物を値 (`ui::Model`: ツールバーの行・マークの図形・番号・注釈の入力欄) で組み、前回と違うときだけ
Tela の文書を宣言し直して版を進める。Tela の部品の押下などで Tela が描き直しを求めたとき、注釈の入力欄が開いている
あいだのカーソルの点滅 (0.5 秒ごと) でも版を進める。いま引いている線は値に入れない (`live_stroke()` で渡す)。
線を確定したとき (離したとき) に初めて、確定した線として値に入る。マークは Tela の描画の上限 (1 キャンバス 256 コマンド・
4096 点) ごとにキャンバスを分ける。

### 焼き込みと JPEG 化 (§6.3、§17.2)

`make_jpeg_shot_encoder(80)` が `IShotEncoder` の実装。フレーム (RGBA8、下から上の行も受ける。アルファは無視して不透明) に
Tela の CPU ラスタ (`tela::paint_drawing`) で、選択の枠・赤ペンの線・配置の前 (破線) と後 (実線) と矢印・番号の丸を描き、
`_ui` の中の baseline JPEG の書き出し (`jpeg::encode_baseline`。YCbCr 4:4:4、T.81 Annex K の量子化表とハフマン表、品質は IJG の倍率) で JPEG にする (メモリの中だけ)。取り込んだ stb は C++ 依存の脆弱性検査 (OSV) で既知の脆弱性が出るため使わない。線の太さと丸の大きさは画像の長辺に比例する。
番号は 3×5 のマスの数字を矩形で描く (焼き込みにフォントを要らない)。大きさの上限とやり直しは core (`encode_shot_images`)。

## 面 (`ergo_live_review_surface`、②c)

`ReviewSurface(ReviewUi&)` は Tela の `PictorSurface` (`Config::font_path`) で UI を CPU で描いた面を持つ。

- `update()` は、`ReviewUi::revision()` が前回描いた版と違うとき、または面の大きさ (論理 × 倍率) が変わったときだけ
  描き直して真を返す (EG-LR-8)。ホストは真のときだけ `image()` (`SurfaceImage { width, height, bgra_premultiplied }`、
  上から下、行の幅 = width × 4) を上げ直す。`PictorSurface::render` は毎回、面全体を描くので、この判断は版の番号だけで行う。
- フォントのパスが空・`PictorSurface` が例外を投げた (読めないフォントなど)・描画中に例外が出たときは、`_surface` の中で受け、
  `ReviewUi::hide(理由)` で UI を出さず (入力も取らない)、理由を `error()` に持って標準エラーに 1 行出す。アプリは止めない。
- 面がある間は、Tela の文字幅をそのフォントの実際の幅にする (注釈の入力欄でクリックした所にカーソルが来るように)。
  面の破棄で Tela の近似に戻す。
- Tela::Pictor (Tela の checkout と `pictor` のターゲット) が無い構成では作らない。configure に理由を 1 行出す。

## 入力の遮断 (`ergo_live_review_input`、②c)

`InputSystemGate(InputSystem&)` が `IInputGate`。`set_blocked(true)` で `InputSystem::requestBlock("live_review.redline")`
の token を 1 つだけ持ち、`set_blocked(false)` と破棄で離す。同じ値の繰り返しは何もしない。他の要求には触らない
(EG-IN-4)。遮断が効くのは `InputSystem::beginFrame()` から (EG-IN-1〜3 は `ergo_input` の側)。

## Tela の配線 (`cmake/ErgoTela.cmake`)

Studio にだけあった Tela の取り込み (`cmake/ErgoStudioTela.cmake`) を `ergo_add_tela()` に移し、Studio と
`ERGO_BUILD_LIVE_REVIEW` の両方から呼ぶ (最初の 1 回だけ取り込む)。

1. パッケージの仕組みの Tela (`Tela::Core` が既にある) は headless: `_ui` は作り、`_surface` は作らない。
2. `ERGO_TELA_SOURCE_DIR` の checkout を `add_subdirectory` する。
3. ライブレビューは `ergo_add_tela(SIBLING)` で、`ERGO_TELA_SOURCE_DIR` が空なら隣の `../Tela` を使う。無ければ
   `_ui` / `_surface` を作らず、configure は止めない。

`pictor` のターゲットがあれば Pictor の archive を決まった場所に置いてファイルとして Tela に渡し (Tela の Pictor の
アダプタはファイルで受ける)、`TELA_BUILD_PICTOR` を ON にする (Tela::Pictor)。glfw と Vulkan もあれば Tela::Gpu。
Tela をリンクする `_ui` / `_surface` / `_overlay` は `ERGO_MECHANICS_VERIFY_SKIP` にあり、`ergo_module_set_verify()` は見ない (EG-LR-7)。

`TelaLayer` は ②d で `ergo_tela_layer` ([tela_layer.md](../../module/tela_layer.md)) に移した。`_overlay` が使う Pictor の
`ui_widget.{vert,frag}` は、Vulkan SDK の glslc でビルド時に `<build>/live_review/shaders/` へ作る
(`ergo_live_review_shaders`。glslc が無ければ `_overlay` を作らない)。

## 部品の境界と配置 (`ergo_live_review_ui_kit`、②d)

- 部品の ID (`TargetRef::id`) は根を除いたノードのパス (`hud/hp_bar`)。`ui_kit_target_id(root, node)` で求める。
- `UiKitBoundaries::hit(x, y)`: その点の前面のノードの鎖を内側から外側へ返す (根は入れない。親の外にはみ出た子も
  見つかる)。`label` は Text なら文言、他は名前。矩形は `UiKitOptions::scale` (ui px → 画面 px) で割って返す。
  `UiKitOptions::pf_ids` に部品 → Pf の要素 ID があれば `attrs` に `{"pfId": ...}` を入れる (Pf がシーンの部品に結ぶ)。
- `UiKitLayoutEditor`: 上書きのキーはシーン (`layout_id` → `frame_id` → `name`、core の決まりと同じ) と部品の ID。
  `apply` は `UIContext::set_rect_override` を呼び、ui px の `HostRect` を返す。知らない部品と幅・高さが 0 以下の矩形は断る。
  `revert` はその上書きを消す。`set_scene` で今のシーンの上書きだけを `UIContext` に入れ直す (別のシーンの同じ ID には効かない)。
  ホストは `Session::set_scene` の前に `set_scene` を呼ぶ。
- 上書きが表に出るのは次の `UIContext::update` から。

## オーバーレイ (`ergo_live_review_overlay`、②d)

### 描き方の選択

Tela の GPU 描画 (`ergo_tela_layer` の `TelaLayer`) を使う。`_surface` の面をテクスチャにして貼る方法もあるが、
Ergo で Tela を使っている Studio の窓が GPU 描画なので同じ道にした (画面全体の面を毎回 GPU に送らない、
シェーダーも Pictor の `ui_widget` を共有する)。`_surface` は GPU の無いホスト (Web・取り込み) のために残す。

### ReviewOverlay

- `ReviewOverlay(ReviewUi&)`: `IRenderLayer`。`FrameComposer` の最後のパス (LOAD) に足す。
- UI の版の番号か大きさが変わったフレームだけ Tela に描き直させる (`set_prepare_each_frame(false)` +
  `request_prepare()`、EG-LR-8)。描いている最中の線は版を進めず、`ReviewUi::live_stroke()` から毎フレーム
  Pictor の `UIRenderer` で丸い点にして描く。
- フォントが空・シェーダーのディレクトリが無い・Tela の描画器が作れないときは UI を出さず
  (`ReviewUi::hide`)、理由を `error()` と標準エラーの 1 行に出す。ゲームの描画は続ける。

### OverlayCapture (`IFrameCapture`、§5.2)

- `install(composer, overlay_pass_index)`: オーバーレイのパスの前のフック (`pre_pass_hook`、パスの外) で
  スワップチェーンの画像を読み出し用のバッファに写し、表示の後のフック (`post_present_hook`) で待ってから
  不透明な RGBA (上から下) にして渡す。UI の入らないフレームになる (ScreenshotBridge と同じ渡し方)。
- 要求は 1 枚の取り込みに相乗りし、同時に読むのは 1 枚だけ。
- ホストが `CaptureOptions::swapchain_transfer_src = true` (Pictor の `enable_swapchain_transfer_src` で
  作ったスワップチェーン) を宣言したときだけ読む。宣言が無ければ要求はすぐ失敗し、撮影は画像なしになる。
- オーバーレイは自分のパス (index 1 以上) に置く。前のパスはスワップチェーンを
  `layout_before_overlay` (既定 `COLOR_ATTACHMENT_OPTIMAL`) で終える。取り込むフレームでは 1 回キューを待つ。

### attach_glfw (EG-LR-4)

- `attach_glfw(GLFWwindow*, ReviewUi&)`: 窓の今の callback (カーソル・ボタン・ホイール・キー・文字) を持ってから
  自分の callback を入れる。入力はまず `ReviewUi` に渡し、使われなかったものだけ前の callback へ渡す。
  赤入れ中は `ReviewUi` が全部使うので、ゲームには何も届かない。
- 戻り値 (`GlfwAttachment`) を捨てるか `detach()` で前の callback に戻す。同じ窓に 2 回は付けない (nullptr)。
- `set_pointer_transform(scale, ox, oy)`: 窓の座標 → UI の座標 ((pos - offset) × scale)。

## デモ (`examples/live_review_demo`、②d)

窓で人が受け入れ 10 / 11 (配置のツールで動かす → 提出 → Pf で「シーンに反映」) を確かめるホスト。
`ergo_world_time`・`ergo_input` (`InputSystemGate`)・`_overlay`・`_ui_kit` をつなぎ、HUD の部品は Pf のシーンと
同じ ID を持つ。Pf の URL とプロジェクトは環境変数で渡す (README)。`--check` は窓を開かない自己検査で、テスト
`example_live_review_demo_check` になる。
