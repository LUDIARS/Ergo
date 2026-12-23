# situation plugin — シチュエーションの編集・検査・保存と、動いているゲームでの確認

## 概要

Ergo 統合開発者ツール (`ergo_studio`、`tools/studio`) の組み込みプラグインの 1 つ。
ゲームのシチュエーション (場面の条件と、その場面で絵と音に出す値。[`../module/situation.md`](../module/situation.md)) を
Studio のタブで扱う。

- **ファイル**: 定義・再現レシピ・アセットの対応表を読み、検査してから保存する。配る用の書き出しも作る。
- **ゲーム**: `ergo_situation_link` でつながったゲームに、ピン留め・値の試し・事実の上書き・再現を頼み、結果を見る。

試し (ゲームへ送るだけ) と保存 (ファイルを書く) は別の経路で、片方がもう片方を起こすことはない。

`ergo_situation` (`ERGO_BUILD_SITUATION`) を組むビルドにだけ入る (`ERGO_STUDIO_HAS_SITUATION`)。
設計の経緯は [`../../plan/2026-12-23-situation-tool-and-stage.md`](../../plan/2026-12-23-situation-tool-and-stage.md) の 8 章。

## 設置場所

- 実装: `tools/studio/plugins/situation/`
  - `situation_plugin.{h,cpp}` — プラグイン本体 (HTTP の経路の振り分け、WS の受け口)
  - `situation_live_routes.cpp` — ゲームへ中継する経路 (`/api/live` と `/api/live/<操作>`)
  - `situation_store.{h,cpp}` — 置き場の読み書き (定義・再現レシピ・対応表・書き出し)。保存の前の検査
  - `situation_paths.{h,cpp}` — プロフィールの 3 つのフォルダと、その外へ出るパスの拒否
  - `situation_files.{h,cpp}` — 一時ファイルに書いてから置き換える書き込み、候補のファイルの一覧
  - `situation_json.{h,cpp}` — 読む経路が返す JSON の組み立て
  - `live_games.{h,cpp}` — つながっているゲームの状態と、`ack` を待っている要求
- タブ: `tools/studio/views/situation_view.{h,cpp}` (一覧・詳細)、`situation_view_live.cpp` (再現・アセット・ライブ)、
  `situation_view_model.{h,cpp}` (画面に依らない判断: 押せない理由、欄から定義を組む、試した値との差)
- 登録: `tools/studio/builtin_plugins.cpp`、`tools/studio/views/view_registry.cpp`、
  用途定義 `tools/studio/domains/game.json`・`cglive.json`、`src/studio/ingress/remote_scope.cpp`
- テスト: `tests/studio/test_studio_situation.cpp` (ctest の `test_studio_plugins` に入る)

## 設定 (プロフィール)

開いているプロジェクトのプロフィール (`*.studio.json`、[game-ops.md](game-ops.md)) に書く。

```json
"situation": {"dir": "data/situation", "scenes": "data", "assets": "assets"}
```

| 項目 | 何の置き場か | プラグインがすること |
|---|---|---|
| `dir` | シチュエーションの置き場 (`set.json`・`keys.json`・`facts.json`・`assets.lock.json`・`situations/`・`stages/`) | 読む・書く |
| `scenes` | 再現レシピが指すシーンのファイルの置き場 | 一覧を出すだけ |
| `assets` | 対応表が指すファイルの置き場 | 一覧を出す・割り当てるファイルがあるか確かめる |

- どれもプロフィールの `root` からの相対パス。`${NAME}` は環境変数。
- `dir` が無いプロフィールでは `GET /api/set` が `{"configured": false, "how": "..."}` を返し、ほかのファイルの経路は 409。
  タブは設定の書き方だけを出す。
- **フォルダを要求の中身で受け取る口は無い**。要求が持てるのは、この 3 つのフォルダからの相対パスと `id` だけ。

## URL

| URL | 役割 |
|---|---|
| (Studio の `situation` タブ) | UI |
| `http://localhost:5170/situation/api/...` | 下の表の経路 |
| `ws://localhost:5170/situation/ws` | ゲーム (`ergo_situation_link`) の入口 |

## HTTP (`/situation/api/...`)

### ファイル

| 経路 | 何をするか | 返すもの |
|---|---|---|
| `GET  health` | 状態 | `{ok, configured, games}` |
| `GET  set` | レイヤー・キー・事実と、定義 1 件ごとの行 | `{configured, usable, errors, warnings, set_hash, layers, keys, facts, definitions: [{id, title, layer, priority, errors, warnings, needs_missing, stages}]}`。`set_hash` は、この置き場を今読んだゲームが `hello` で名乗る版 (`ergo::situation::set_hash`) |
| `GET  situation?id=` | 定義 1 件 | `{definition, findings, stages, needs: [{id, asset, kind, state, file, name}]}`。無ければ 404 |
| `POST situation` | 定義 1 件を検査して保存。体は `{definition, create?}` | `{ok, file, findings}`。断るとき 422 と `findings` |
| `POST situation/delete` | 定義 1 件を消す。体は `{id}` | 再現レシピが指していれば 409 |
| `GET  check` | 全体の検査 | `{usable, findings}` |
| `GET  stages` | 再現レシピの一覧 | `{stages: [{id, situation, title, recipe}]}` |
| `POST stage` | 再現レシピ 1 件を検査して保存。体は `{recipe}` | `{ok, file, findings}` |
| `POST stage/delete` | 再現レシピ 1 件を消す。体は `{id}` | |
| `GET  lock` | 対応表 | `{entries: [{asset, kind, state, file, name, by, tags}]}` |
| `POST lock/assign` | 人の手での割り当て。体は `{asset, kind?, file}` か `{asset, kind?, name}` | `state: resolved`・`by: human` で書く |
| `GET  files?kind=scenes\|assets&q=` | 置き場の下のファイルの一覧 (最大 500 件) | `{kind, files, truncated}`。`scenes` は `*.scene.json` だけ |
| `POST export` | 配る用の書き出しを `<dir>/out/situation.pack.json` に書く | 全体に誤りがあれば 422 と `findings` |

所見 (`findings`) の 1 件は `{severity, code, situation, path, message}` (`code` は `SIT-C01`〜`C09`)。

### 保存の約束

- **検査してから書く**。保存する 1 件を今の置き場の内容に重ねて `check_set` を通し、次のどちらかの誤りがあれば
  書かずに 422 と所見を返す。
  - 保存する `id` についての誤り
  - 保存の前には無かった誤り (この保存がほかの定義やレシピを壊す場合)
- 保存の前からあった、ほかのファイルの誤りは保存を止めない (壊れた置き場を 1 件ずつ直せるようにするため)。
  注意 (warning) は保存を止めず、返事の `findings` に入る。
- `create: true` は、同じ `id` の定義があれば 409 (上書きしない)。
- 書く先は `situations/<id>.situation.json` と `stages/<id の / を __ にしたもの>.stage.json` に決まっている。
  同じ `id` が別の名前のファイルにあるときは 409 (2 つのファイルに同じ `id` を作らない)。
- **一時ファイルに書いてから置き換える** (読む側が半分だけ書かれたファイルを見ない)。
- 知らない項目は消さない。体の `definition`・`recipe` をそのままファイルにする (`schema` が無ければ足す)。

### 置き場の外を断る

- 要求のパスは `ergo::situation::is_contained_relative_path` (`..`・絶対パス・ドライブ・`\` を断る) と
  `plugins/common/safe_path` を通す。
- 途中のフォルダがリンクで置き場の外へ出るパス、行き先そのものがリンクのパスも断る (400)。
- ファイルの一覧はリンクをたどらず、リンクを載せない。
- 置き場の読み込み (`load_set_from_dir`) はリンクを読まない (モジュール側の約束)。

### 変更の口の守り

- `POST` は全部 `plugins/common/mutation_guard` を通す (loopback の Host、同一 Origin、`application/json`)。
- 遠隔の口 (`net::Gate::remote`) からの `POST` は 403。`src/studio/ingress/remote_scope.cpp` の `kLocalOnly` にも
  `/situation` がある。読む経路 (`GET`) は遠隔の口でも読める。

### ゲーム

| 経路 | 何をするか |
|---|---|
| `GET  live` | `{games: [{app, conn, caps, set_hash, state, reports}], requires: {<操作>: <caps の名前>}}`。`reports` は `stage_report` の最後の 20 件 |
| `POST live/pin` | `{layer, id}` |
| `POST live/unpin` | `{layer}` |
| `POST live/preview` | `{values: {<キー>: <値>}}` |
| `POST live/preview_clear` | |
| `POST live/fact` | `{facts: {<事実>: <値>}}` で上書き。`{clear: [<事実>...]}` で解除 (空の配列は全部解除) |
| `POST live/stage` | `{id}`。**Studio が保存済みのレシピを読み、中身をゲームへ送る** (ゲームはファイルを開かない) |
| `POST live/stage_clear` | |
| `POST live/capture` | `{id, situation}`。返事の `recipe` に今の状態のレシピが入る。**ファイルは書かない** |
| `POST live/reload` | ゲームに定義を読み直させる |

- どれも体に `app` を持てる。省くと、つながっているゲームがちょうど 1 つのときだけそれに送る。
- 送ったあとゲームの `ack` を待ち、**2 秒**で時間切れにする。
- この経路はファイルを書かない。`live/capture` で届いたレシピは、利用者が確かめて `POST stage` で保存するまでファイルにならない。

返事:

| 場合 | 状態 | 体 |
|---|---|---|
| できた | 200 | `{ok: true, app}` (`capture` は `recipe` も) |
| ゲームがつながっていない (`app` が見つからない、省いたのに 0 個か 2 個以上) | 409 | `{ok: false, reason: "not_connected", err}` |
| ゲームの `caps` に無い操作 | 409 | `{ok: false, reason: "unsupported", err}` |
| 体が足りない・レシピが読めない | 400 | `{ok: false, reason: "bad_request", err}` |
| ゲームが断った (`ack.ok: false`)、待っている間に切れた | 409 | `{ok: false, reason: "refused", err}` |
| 2 秒たっても `ack` が無い | 504 | `{ok: false, reason: "timeout", err}` |

操作と、要る `caps`:

| 操作 | `caps` |
|---|---|
| `pin`・`unpin`・`fact` | `pin` |
| `preview`・`preview_clear` | `preview` |
| `stage`・`stage_clear` | `stage` |
| `capture` | `capture` |
| `reload` | `reload` |

事実の上書きには専用の `caps` が無い。ピン留めと同じ条件 (開発用のビルドで、ランタイムがつながっている) で
使えるので、`pin` で見る。

## WS (`/situation/ws`)

取り決めは [`../module/situation.md`](../module/situation.md) の「ツールとの取り決め」が正本 (フレームは `type` で分ける)。
プラグイン側の扱い:

- ゲームの `hello` で、その接続を `app`・`caps`・`set_hash` で覚える。`hello` の前のフレームは捨てる。
- `state` は最新の 1 通だけ持つ。`stage_report` は接続ごとに最後の 20 件を持つ。
- `ack` と `stage_captured` は、`seq` が合う待っている要求へ渡す。知らない `seq` は捨てる。
- 接続が閉じたら、そのゲームの状態を捨て、待っている要求を「切れた」で終わらせる。
- 4 MiB を超えるフレーム、JSON のオブジェクトでないフレームは捨てる。

## タブ

| 区画 | 出すもの | できること |
|---|---|---|
| 一覧 | 定義 (名前・レイヤー・優先度・誤りと注意の数・足りないアセットの数・レシピの数)。つながっていれば `[有効]`・`[候補]`・`[ピン留め]` | レイヤーと名前で絞る、選ぶ、新しく作る、検査、書き出し、読み直す |
| 詳細 | 名前・レイヤー・優先度・説明・タグ、条件 (JSON と節の木、今のゲームでの三値と足りない事実)、キーごとの値 (型・範囲・既定値) | 編集、検査して保存、消す、ピン留めと解除、試す、試した値を定義に書く |
| 再現 | その定義のレシピ、再現の結果 (手順・省いた数・読んだファイルの数・ms)、同じレシピの 1 回目と 2 回目の比較 | 再現、解く、今の状態をレシピにする、レシピの編集と保存、消す |
| アセット | `needs` と対応表の状態 (`resolved`・`ambiguous`・`missing`)、実物 | 置き場のファイルの候補を探し、手で割り当てる |
| ライブ | つながっているゲーム (できること・定義の版)、事実 (上書きの印)、変わったキー | 事実の上書きと解除、定義の読み直し |

- **押せない操作は、ボタンの代わりに理由の付いた行で出す** (例: `再現 (押せません: ゲームがつながっていません)`、
  `試す (押せません: つながっているゲームが対応していません (preview))`)。画面の部品に「押せないボタン」が無いため、
  ボタンそのものを出さない形にした。判断は `situation_view_model::blocked_reason` (`GET live` の `requires` と `caps`)。
- 「試す」は右の欄 (試す値) を `live/preview` で送るだけで、左の欄 (保存する値) にもファイルにも触れない。
- **試しは「ゲームが受け取って、今も出している値」**として持つ (`situation_view_model::Try`)。欄に入れただけで送っていない
  値は試しに入らない。「試しをやめる」が通ると、試しと、試す値の欄と、違いの一覧が消える。試しを送った先のゲームが
  切れたとき (つなぎ直して別の接続になったときも) も試しは終わり、違いの一覧と「この値を定義に書く」は出ない。
  欄に入れた文字は残るので、つなぎ直したあとにもう一度「試す」で送れる。
- 「この値を定義に書く」は、ゲームで試している値と保存してある値の違いの一覧から選んだキーだけを定義に書き、
  `POST situation` で保存する。保存しても試しは終わらない。
- **保存はファイルを書くだけで、ゲームには届かない。** ゲームが名乗る版 (`GET live` の `set_hash`) が、保存してある
  定義の版 (`GET set` の `set_hash`) と違うあいだ、タブのいちばん上に「ゲーム (名前) は、保存してある定義と違う版で
  動いています」の行と「定義を読み直す」のボタンを出す (`situation_view_model::stale_set_line`)。保存・値を定義に書く・
  アセットの割り当てのどれで版が変わっても同じ行が出る。読み直しをタブが勝手に送ることはない (試しと保存が互いを
  起こさないのと同じ約束)。レシピは再現のたびに Studio が中身を送るので、レシピの保存では版は変わらない。
- 「今の状態をレシピにする」で届いたレシピは編集の欄に入るだけで、「レシピを検査して保存」を押すまでファイルにならない。
- ゲームがつないだ・切れた・状態を送ったとき、タブは `GET live` を取り直す (`state` による取り直しは 1 秒に 5 回まで)。

## 今回入れていないもの

記録と VLM の観察、Clio でのアセットの解決、アセットの作成の依頼、提案・採用・確定の流れ。
これらの項目やボタンはタブに置いていない (統合設計 `spec/plan/2026-12-23-situation-workflow.md` の後の段)。

## テスト

`tests/studio/test_studio_situation.cpp` と `_guard`・`_live`・`_model` (共有の補助は `situation_test_support.h`。解析の時間の上限のため役割ごとに分けてある):

| 見ること | 受入条件 |
|---|---|
| 設定なしのプロフィール (`set` は `configured: false`、ほかは 409) | |
| 各経路 (`set`・`situation`・`check`・`stages`・`lock`・`files`・`export`) の形 | |
| 定義の作成 → 検査 → 保存 → 読み直し、知らない項目が残ること、一時ファイルが残らないこと | T-8 の一部 |
| 検査で誤りのある保存を断り、ファイルが変わらないこと | |
| 置き場の外を指す `id`・パス・リンクを断ること | T-6 |
| レシピが指している定義を消せないこと | |
| 変更の口の守り (Host・Content-Type・遠隔の口) | |
| 中継 (`ack` を待って返す、`stage` はファイルの中身を送る、`capture` はファイルを書かない) | T-8 の一部 |
| 時間切れ、ゲームが断ったとき、切れたとき | |
| つながっていない・`caps` に無い操作の返事と、タブの「押せません」の行 | T-9 |
| 欄から定義を組む、試した値との差、選んだキーだけ書く | T-8 の一部 |
| `set` の `set_hash` が置き場を読んだゲームの版と同じで、値の保存で変わり、レシピの保存で変わらないこと | T-8 の一部 |
| 保存したファイルの数字が指数の形 (`5e+01`) にならないこと | |
| 試しは送った先の接続と一緒に終わること、版が違うときの行の文 | T-9 |

`tests/studio/test_studio_views.cpp` (タブを窓なしで描いて押す): つながっていないときの「押せません」の行、版が違うときの行と
「定義を読み直す」で行が消えること、欄に入れただけでは「この値を定義に書く」が出ないこと、「試しをやめる」で欄と
違いの一覧が消えること、ゲームが切れると違いの一覧と「この値を定義に書く」が消えること。

T-8 の通し (例のゲームを `--studio` でつないで人が操作する) は、人の指示があったときに行う。
