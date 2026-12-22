# LiveReview モジュール定義 (`ergo_live_review` の core と `_http`)

設計の正本: Praeforma `spec/plan/2026-12-22-live-review.md` (以下「設計」)。この文書は、そのうち
②b (core・`_http`・C の橋・配置の指摘) の範囲を写したもの。`_ui` / `_surface` (②c)、`_overlay` /
`_ui_kit` / `examples/live_review_demo` (②d)、`ergo_live_review_input` (②c) は別の PR で足す。

## 概要

動いているアプリをその場で止め、画面に赤ペン・選択・配置の指摘を付け、Praeforma (Pf) へ
「仕様修正タスク」として送る。core は状態と指摘を持ち、本文 `pf-live-review/1` を組み立てて、
未送信の保管 (outbox) から送る。描画・窓・Tela・curl には依存しない (EG-LR-7)。

| ターゲット | 依存 | 役割 | この PR |
|---|---|---|---|
| `ergo_live_review` (core) | `ergo_world_time`・`ergo_common` (jsonm)・`ergo_io`・Threads | 状態・指摘・線の簡約・消しゴムの当たり判定・本文・outbox・設定・C の橋 | ○ |
| `ergo_live_review_http` | core・`ergo_http` (curl) | `ITransport` の実装 (§11) | ○ (`ERGO_BUILD_HTTP` のときだけ) |
| `ergo_live_review_ui` / `_surface` / `_overlay` / `_ui_kit` / `_input` | — | UI・描画・境界の供給・入力の遮断 | ②c / ②d |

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

## カテゴリ

システム

## 所属ドメイン

observability (`spec/domains/observability.domain.json`)

## 必要なデータ

- `Config` (ホストが渡す): Pf の URL (Pf のカタログ由来の `PRAEFORMA_URL`。コードに書かない)・
  プロジェクト ID・任意のトークン (保存もログ出力もしない)・アプリ名とビルド・`engine`・保存先・
  「修正で自動停止」(既定 ON)・`send_layout` (既定 OFF、§13 の ②b の行)。
- 未送信の保管: `<storage_dir>/outbox/<clientSubmissionId>.json` (本文だけ。トークンは入れない)。

## 依存

- `ergo_world_time`: 停止の要求 (`acquire_pause` / `release_pause`)。`IPauseSource` の既定の実装
  `world_time_pause()` がこれを包む。無効版 (token 0) は「このアプリは停止できない」(`can_pause = false`)。
- `ergo_common` (jsonm): `attrs` と Pf の応答の検査 (上限付き)。
- `ergo_io`: outbox のファイル。
- `ergo_input` には依存しない。入力の遮断は `IInputGate` で受ける (`ergo_live_review_input` は ②c)。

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

`ergo_ui_kit` の上書き (無いとき今と同じ結果) は ②d の PR で書く。
