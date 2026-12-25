# Situation モジュール定義

## 概要

`ergo_situation` は **シチュエーション** を扱う。シチュエーションは「いまどんな場面か」を表す定義で、
成り立つ条件 (`when`) と、その場面で絵と音に出す値 (キー) を持つ。ゲームは毎 tick に事実 (`Facts`) を渡し、
`Runtime` がレイヤーごとに有効な定義を 1 つ選び、キーの値を重ね合わせて、ホストが当てる指示 (`Directive`) を出す。
絵や音へ実際に当てるのはホストで、このモジュールは Pictor にも Sonus にも依存しない。

ターゲットは 5 つと、コマンド 1 つに分かれる。

| ターゲット | オプション | 役割 | リンクするもの |
|---|---|---|---|
| `ergo_situation` | `ERGO_BUILD_SITUATION` | 形式の読み書き、三値の条件、選択、重ね合わせと遷移、検査、配る用の書き出し | `ergo_common` |
| `ergo_situation_stage` | `ERGO_BUILD_SITUATION_STAGE` | **再現**。再現レシピから、遊んでそこまで進めずに世界をその場面にする | `ergo_situation`・`ergo_scene`・`ergo_cast`・`ergo_blackboard`・`ergo_resource` |
| `ergo_situation_link` | `ERGO_BUILD_SITUATION_LINK` | Ergo Studio の `situation` プラグインとつなぐゲーム側のクライアント | `ergo_situation`・`ergo_situation_stage`・`ergo_common_ws` |
| `ergo_situation_trace` | `ERGO_BUILD_SITUATION_TRACE` | 遊んだ**記録** (画面・事実・音) の書き手と読み手。開発用 | `ergo_situation` |
| `ergo_situation_observe` | `ERGO_BUILD_SITUATION_OBSERVE` | 記録と観察カードから区間・条件の候補・下書きを出す。開発用で、ゲームには入れない | `ergo_situation`・`ergo_situation_trace` |
| `ergo_situation_cli` (コマンド) | `ERGO_BUILD_SITUATION_OBSERVE` | 上をファイルからファイルへ通す (`tools/situation_cli/`) | `ergo_situation_observe` |

記録からの切り出し (下の 3 つ) の形・規則・テストは [`situation_observe.md`](situation_observe.md) にある。この文書はコアと再現とつなぎを書く。

- 公開ヘッダは全部 `include/ergo/situation/`、ソースは全部 `src/situation/`。
- コア (`ergo_situation`) は他のモジュールに依存しない。シーン・キャスト・変数・アセットに触れるのは
  `ergo_situation_stage` だけで、触れ方は役ごとの薄い口 (`stage_hosts.h`) に分けてある。
  ホストは標準の実装 (`stage_standard.h`) を使うか、自分の口を渡す。
- `ERGO_BUILD_SITUATION_LINK=ON` のとき、`ergo_situation` に `ERGO_SITUATION_DEV` が PUBLIC で付く。
  これが無いビルド (配るビルド) では、ピン留め・試し・事実の上書き・再現は何もせず `false` を返す
  (`dev_build()` で分かる)。
- Studio 側のタブとプラグインは `tools/studio/plugins/situation/` にあり (`tool_plugins: [situation]`)、
  仕様は [`spec/feature/tool/situation.md`](../tool/situation.md)。このモジュールはそれに依存しない。
- 設計の経緯は [`spec/plan/2026-12-23-situation-tool-and-stage.md`](../../plan/2026-12-23-situation-tool-and-stage.md)、
  例は [`examples/situation_stage/`](../../../examples/situation_stage/README.md)。

## カテゴリ

システム

## 所属ドメイン

`scene-composition` (シーンの組み立て)。場面の定義と、その場面の再現。

## 必要なデータ

シチュエーションの置き場 (フォルダ 1 つ)。`load_set_from_dir` はこの直下と `situations/`・`stages/` の
通常ファイルだけを読む (リンクは読まない。1 ファイル 1 MiB まで)。

```text
<dir>/set.json                          レイヤー、単位、既定の待ちと遷移
<dir>/keys.json                         キーの一覧
<dir>/facts.json                        事実の一覧 (検査とツールの表示用。無くてもよい)
<dir>/assets.lock.json                  抽象アセット → 実物の対応表 (無くてもよい)
<dir>/situations/<id>.situation.json    定義
<dir>/stages/<名前>.stage.json          再現レシピ (`id` の `/` はファイル名で `__`)
```

### `set.json` (`ergo-situation-set-v1`)

```json
{"schema": "ergo-situation-set-v1", "unit": "tick",
 "layers": [{"id": "place", "title": "Place"}, {"id": "weather"}, {"id": "event"}],
 "enter_hold": 0, "exit_hold": 1, "transition": {"in_ms": 400, "out_ms": 400}}
```

- `layers` は下から上の順 (後ろのレイヤーの値が勝つ)。1〜16 個。
- `unit` は待ちを数える単位。`tick` は毎 tick、`page` はホストが `advance_unit()` を呼んだ回数。

### `keys.json` (`ergo-situation-keys-v1`)

```json
{"schema": "ergo-situation-keys-v1", "keys": [
  {"key": "look.exposure", "channel": "look", "type": "number", "min": -4, "max": 4,
   "default": 0, "blend": "linear", "apply": "frame", "title": "Exposure"}]}
```

- `type` は `bool` / `number` / `string`。`blend` は `linear` (数だけ) / `step`。
- `apply` は当て方の目安をホストへ伝える (`frame` 毎フレーム、`swap` 差し替え、`rebuild` 作り直し)。

### `facts.json` (`ergo-situation-facts-v1`)

```json
{"schema": "ergo-situation-facts-v1", "facts": [
  {"fact": "clock.hour", "type": "number", "title": "Hour", "source": "blackboard", "ref": "clock.hour"}]}
```

`source` が `blackboard` の事実は、「今の状態をレシピに保存」で `ref` の変数を読む対象になる。

### 定義 (`ergo-situation-v1`)

```json
{"schema": "ergo-situation-v1", "id": "harbor-night", "title": "Harbor at night",
 "layer": "place", "priority": 10,
 "describe": {"summary": "Night at the harbor", "tags": ["harbor", "night"]},
 "when": {"all": [{"fact": "area.name", "op": "eq", "value": "harbor"},
                  {"any": [{"fact": "clock.hour", "op": "ge", "value": 19},
                           {"fact": "clock.hour", "op": "lt", "value": 5}]}]},
 "enter": {"hold": 0}, "exit": {"hold": 1}, "transition": {"in_ms": 800, "out_ms": 600},
 "needs": [{"id": "amb", "asset": "asset:harbor-night/ambience", "kind": "sound.ambience"}],
 "channels": {"look": {"values": {"look.exposure": -0.6, "look.lut": "night_teal"}}}}
```

- 条件の節は `all` / `any` / `not` / `{fact, op, value}`。`op` は `eq` `ne` `lt` `le` `gt` `ge` `in` `exists`。
  `in` の値は一覧か `{"from": a, "to": b}` (a 以上 b 未満)。入れ子は 8 段、節は 64 個まで。
- `when` の無い定義は、事実では有効にならない (ピン留めか再現でだけ有効になる)。
- `describe` と、このライブラリが知らない項目は、読んで書き戻しても残る (`to_json(Definition)`)。

### 対応表 (`ergo-situation-assets-lock-v1`)

```json
{"schema": "ergo-situation-assets-lock-v1", "entries": [
  {"asset": "asset:harbor-night/ambience", "kind": "sound.ambience", "state": "resolved",
   "file": "audio/harbor_night_loop.bin", "tags": ["harbor", "night"], "by": "human"}]}
```

`state` は `resolved` / `ambiguous` / `missing`。`file` はアセットの置き場からの相対パス。
ファイルでない実物 (音楽の状態名など) は `name` に書く。

### 再現レシピ (`ergo-situation-stage-v1`)

```json
{"schema": "ergo-situation-stage-v1", "id": "harbor-night/pier", "situation": "harbor-night",
 "scenes": [{"file": "harbor.scene.json"}, {"file": "night_pier.scene.json"}],
 "cast": [{"scene": "dock", "active": true, "actors": {"lamp": true, "gull": false}}],
 "blackboard": {"clock.hour": 23},
 "facts": {"area.name": "harbor", "clock.hour": 23},
 "camera": {"scene": "night_pier", "pos": [0, 1.6, -4], "target": [0, 1.2, 0], "fov_deg": 50},
 "assets": ["asset:harbor-night/ambience"],
 "locator": {"chapter": 2}, "pin": true}
```

- `scenes[].file` はシーンの置き場からの相対パス。`assets` を省くと `situation` の `needs` を全部読む。
- `locator` はホストだけが意味を知る行き先で、そのまま「行き先の口」へ渡す。
- 上限: シーン 32、キャスト 64、アクター 1024、変数と事実それぞれ 256、アセット 256。

### 配る用の書き出し (`ergo-situation-pack-v1`)

`export_set()` が 1 つの JSON にまとめる。入るのは `set`・`keys`・定義の実行に要る項目・対応表の `resolved` の行。
`describe`・`title`・`facts.json`・`stages/`・対応表の `tags` と `by`・知らない項目は入らない。
`load_pack_from_memory()` で読み、同じ事実に対して置き場から読んだときと同じ結果になる。

## 依存

- C++17 標準ライブラリ: `<string>` `<vector>` `<map>` `<memory>` `<functional>` `<optional>` `<filesystem>` `<chrono>` `<mutex>`
- `ergo_common` (`jsonm`)。コアの依存はこれだけ
- `ergo_situation_stage`: `ergo_scene` (`Scene::load_json`・`SceneGraph`)、`ergo_cast`、`ergo_blackboard`、`ergo_resource` (`load`)
- `ergo_situation_link`: `ergo_common_ws` (`ws::Client`、PRIVATE)
- (テスト) GoogleTest 互換 mini-gtest

## 変数

- `Facts`: ゲームの値と、開発用の上書き。それぞれ 1024 個まで。上書きがあれば上書きが見える
- `Runtime`: レイヤーごとの有効・候補・ピン留め・入りと出の待ちの数、キーごとの出力・目標・遷移の経過、
  直前の評価 (定義ごとの三値)、溜めたイベント (256 件まで。超えたら古いものから捨てる)
- `StageDirector`: いま再現が組み立てているもの (`StageState`: 自分がマウントしたシーン、書いたキャスト・変数・
  事実の上書き・カメラ、持っているアセット、ピン留め、再現の前の値)、進行中の要求、最後の報告、
  解析済みのシーン文書のキャッシュ (64 件)、読み込み済みのアセットのキャッシュ (既定 256 MiB)
- `Link`: 届いた要求の列 (256 件まで)、最後に送った `state`、最後に送った報告の通し番号

## 作業

### 入力

| 口 | ヘッダ | 何をするか |
|---|---|---|
| `load_set_from_dir` / `load_set_from_memory` / `load_pack_from_memory` | `load.h` | 置き場・メモリ・配る用の書き出しから `Set` と `AssetLock` と所見を作る。誤りがあっても止まらず、読めた分と所見を返す |
| `check_set` / `seal_set` | `check.h` | 静的な検査。`seal_set` はコードで組んだ `Set` を使える状態にする |
| `Facts::set` / `set_override` | `facts.h` | 事実を渡す / 開発用に上書きする |
| `Runtime::tick(facts, dt_ms)` | `runtime.h` | 1 tick 進める。`unit: page` のホストはページが進んだときに `advance_unit()` |
| `Runtime::pin` / `unpin` / `preview` / `preview_clear` | `runtime.h` | 開発用。レイヤーを定義に固定する / キーの値を試す |
| `Runtime::swap_set` / `set_lock` | `runtime.h` | 動かしたまま定義・対応表を差し替える |
| `plan_stage` / `plan_clear` | `stage_plan.h` | 今の状態とレシピから手順を出す純関数 |
| `StageDirector::request` / `request_clear` / `tick_boundary` | `stage_director.h` | 再現を要求する / 解く / tick の境目で進める |
| `StageDirector::capture` | `stage_director.h` | 今の状態をレシピにする |
| `Link::connect` / `attach` / `set_reload` / `poll` | `link.h` | ツールとつなぐ。届いた要求は `poll()` が tick の境目で当てる |

### 出力

- `Runtime::directive()`: 全部のキーの今の値 (`changed` は前の tick と違うとき。最初の tick は全部 `true`) と、
  有効な定義の `needs` を対応表で引いた結果
- `Runtime::drain_events()`: 入りと出のイベント。`Runtime::snapshot()`: レイヤーと定義の状態 (ツールの表示用)
- 所見 (`Finding`): 符号 `SIT-C01`〜`SIT-C09`、重さ (誤り / 警告)、定義の id、場所、文
- `StageReport`: 当てた手順の数、省いた数、マウントしたシーン、使い回したシーンとアセット、読んだファイルの数とバイト数、
  準備と適用の ms、かかった境目の数、失敗の一覧 (`fatal` が真ならそこで止まった)
- `export_set()` / `to_json(...)`: 配る用の書き出し、定義・レシピ・対応表の JSON
- `Link` が送る通 (下の「ツールとの取り決め」)

### タスク

**条件 (三値)**。節の値は真・偽・不明。事実が無い、型が違う、順序の無い型を比べた、のどれも不明になる
(`exists` だけは無いことを偽と答える)。`all` は偽が 1 つでもあれば偽、無くて不明があれば不明。`any` は真が 1 つでもあれば真、
無くて不明があれば不明。`not` は不明を不明のまま返す。**不明は真として扱わない**。数は丸めずに比べ、型の変換はしない。

**選択 (レイヤーごと、tick ごと)**。

1. 条件が真の定義のうち、優先度が高いもの、同じなら `id` が小さいものが候補になる。
2. 有効な定義の条件が真の間は、優先度が**より高い**候補だけが取って代われる (同じ優先度の間でばたつかない)。
3. 候補は、入りの待ち (`enter.hold`) の数だけ続けて候補であり続けたら有効になる。途中で外れたら数え直す。
4. 有効な定義の条件が真でなくなり、候補も無いときは、出の待ち (`exit.hold`) の数だけ待ってからレイヤーが空になる。
   その間に条件が真に戻れば待ちは取り消す。
5. ピン留めされたレイヤーは、事実に関係なくその定義になる。

**値の重ね合わせと遷移**。キーの目標は、既定値に、下のレイヤーから順に有効な定義の値を上書きしたもの。
目標が変わったとき、`linear` の数のキーは今の出力から新しい目標へ、切り替わった定義の `transition`
(入るときは入る側の `in_ms`、空になるときは出る側の `out_ms`) の時間で動く。切り替わった tick の出力は元のまま、
次の tick から `dt_ms` だけ進む。遷移の途中で目標が変わったら、そのときの出力から向き直す。
`step` のキーと文字列・真偽は切り替わった tick に変わる。試し (`preview`) があるキーは試しの値が出る
(範囲に収める)。試しを消すと、その間も進んでいた重ね合わせの値へ戻る。

**検査の符号**。

| 符号 | 重さ | 何か |
|---|---|---|
| `SIT-C01` | 誤り | `id` の重複や形の違い、知らないレイヤー |
| `SIT-C02` | 誤り | 知らないキー、値の型違い、範囲の外、真偽や文字列のキーに `linear` |
| `SIT-C03` | 誤り | 条件の形 (知らない `op`、入れ子が深すぎる、`in` の値の形) |
| `SIT-C04` | 警告 | 条件が `facts.json` に無い事実を読む、または型が合わない |
| `SIT-C05` | 警告 | 同じレイヤーに同じ優先度の定義がある (`id` の順で決まる) |
| `SIT-C06` | 警告 | `needs` が対応表に無い、または `resolved` でない |
| `SIT-C07` | 警告 | `when` が無い |
| `SIT-C08` | 誤り | レシピが知らないシチュエーションを指す、パスが置き場の外を指す |
| `SIT-C09` | 誤り | 上限を超えた、壊れた JSON、スキーマ違い |

誤りが 1 つでもある `Set` は `usable()` が偽で、`Runtime` はそれを受け取らない (レイヤーもキーも無い状態になる)。

**再現 (`ergo_situation_stage`)**。速さは 4 つの仕組みで出す。

1. **差分だけ当てる**。`plan_stage(今の状態, レシピ, 定義)` が、足りない分だけの手順を返す。
   もうマウントしてあるシーン、同じ値のキャスト・変数・事実・カメラ、持っているアセットは「省いた」に数える。
2. **使い回す**。解析済みのシーン文書と読み込み済みのアセットを覚えておく。ファイルの大きさと更新時刻が同じなら
   読まない。シーンは時刻だけ変わって中身が同じなら解析し直さない。アセットのキャッシュは上限を超えたら、
   いまのレシピが持っていないものを古い順に捨てる。
3. **準備と適用を分ける**。ファイルを読む・解析するのは準備で、世界には触れない。世界を書き換えるのは
   `tick_boundary()` の 1 回の中だけ。`StageOptions::prepare_budget_ms` を決めると、準備を境目ごとに分ける。
4. **測る**。毎回 `StageReport` を出す。

適用の順: 行き先 → 外すシーン (新しい順) → マウント (レシピの順) → キャスト → 変数 → 事実の上書きの解除と設定 →
カメラ → アセットの解放 → ピン留めの解除と設定。前のレシピが書いたキャスト・変数・カメラは、次のレシピが
触れなければそのまま残り、`request_clear()` で再現の前の値に戻る。事実の上書きは、次のレシピに無いものを外す。
マウント済みのシーンは、ファイルの中身が変わっても解くまで読み直さない。

役の口 (`stage_hosts.h`) は `ISceneStage`・`ICastStage`・`IBlackboardStage`・`ICameraStage`・`IGotoStage`・`IAssetStage`。
どれも無くてよく、無い口が要る手順は「このホストでは対応していない」と報告されて、ほかの手順は当たる。
標準の実装 (`stage_standard.h`) は `SceneGraphStage` (シーンとカメラ)・`CastStage`・`BlackboardStage`
(`bool`・`int32_t`・`int64_t`・`float`・`double`・`std::string` の 6 つの型。合わない値は失敗にし、黙って切り捨てない)。
`SceneGraphStage` のカメラはシーン側が単精度で持つ。`read_camera` は、その単精度の値に読み戻せるいちばん短い十進の数を
返す (レシピで `1.6` と置いた高さは `1.6` で返り、`1.600000023841858` にはならない)。取り込んだレシピに、置いた数が
そのまま出るようにするため。

再現の約束:

| # | 約束 |
|---|---|
| `STG-INV-01` | `plan_stage` と `plan_clear` は純関数。同じ入力に同じ手順を返す |
| `STG-INV-02` | 再現の役が外すのは、自分がマウントしたシーンだけ |
| `STG-INV-03` | 読むファイルは置き場 (`StageRoots`) の下だけ。外を指すパスは読まずに誤りにする (リンクをたどった先も見る) |
| `STG-INV-04` | 世界を書き換えるのは `tick_boundary()` の中だけ。準備は世界に触れない |
| `STG-INV-05` | 同じレシピを続けて 2 回要求したとき、2 回目はファイルを 1 つも読まず、手順は全部「省いた」になる |
| `STG-INV-06` | `request_clear` のあと、キャスト・変数・カメラは再現の前の値に戻る |
| `STG-INV-07` | `ERGO_SITUATION_DEV` の無いビルドでは、再現の役は作れても何もしない (要求は失敗を返す) |

読むファイルの上限は、シーン 8 MiB、アセット 64 MiB。対応表で `resolved` でないアセットは止めずに失敗として報告する。
読めないシーンやアセットのファイルは、世界に触れる前にその回を止める。

**ツールとの取り決め (`ergo_situation_link`、`ws://host:5170/situation/ws`、JSON、1 フレーム 1 通)**。

ゲーム → ツール:

| `type` | 中身 |
|---|---|
| `hello` | `app`、`proto: 1`、`caps` (`pin`・`preview`・`stage`・`capture`・`goto`・`reload` のうち対応するもの)、`set_hash` |
| `state` | `layers` (有効・候補・ピン留め)、`definitions` (三値と足りない事実)、`facts` (上書きの印付き)、`values` (全部のキーの値)、`changed` (その tick に変わったキー)、`stage` (再現の段階。再現の役が無ければ `none`) |
| `ack` | `seq`、`ok`、`error` |
| `stage_report` | `phase`、`report` (`StageReport`) |
| `stage_captured` | `seq`、`recipe` (レシピの JSON) |

ツール → ゲーム (どれも `seq` を持ち、ゲームは必ず `ack` を返す):

| `type` | 中身 |
|---|---|
| `pin` / `unpin` | `layer`、`id` (`unpin` で `layer` を省くと全部外す) |
| `preview` / `preview_clear` | `values: {キー: 値}` |
| `fact_override` / `fact_clear` | `facts: {事実: 値}` / `facts: [名前]` (省くか空なら全部) |
| `stage` | `recipe` にレシピの JSON そのもの (ゲームはファイルを読みに行かない) |
| `stage_clear` | — |
| `capture_stage` | `id`、`situation` |
| `reload` | — (ホストが `set_reload` で渡した処理を呼び、`hello` を送り直す) |

- 受信はソケットのスレッドで列に入れるだけ。当てるのは `poll()` (ホストのスレッド、tick の境目)。
- `state` は変わったときと、変わらなくても 500 ms に 1 回送る。1 通は 256 KiB まで。超えるときは事実の一覧を切り、
  `truncated: true` を付ける。
- 受け取る 1 通は 1 MiB まで。壊れた JSON、知らない `type`、上限を超えた通は当てずに `ack {ok:false}`。
- 覚える要求は 256 件まで。超えたら新しいものを断る。
- ツールからファイルの場所は来ない。ゲームが読むのは、ゲームが自分で決めた置き場の下だけ。
- `set_transport()` で送る口を差し替えられる (テストと、自前のソケットを持つホスト用)。

**スレッド**。`Facts`・`Runtime`・`StageDirector` はゲームの tick のスレッドだけで使う (内部に鍵は無い)。
`Link` は `receive()` だけがどのスレッドからでも呼べる。

## テスト

実行は人の指示があったときだけ行う。

| 置き場 | 見ること |
|---|---|
| `tests/situation/test_condition.cpp` | 三値の表、欠けた事実が真にならないこと、型違い、`in` の範囲、入れ子と節の数の上限、JSON の往復 |
| `tests/situation/test_selection.cpp` | 優先度と `id` の順、入りと出の待ち、ばたつかないこと、`page` 単位、ピン留め、定義の差し替え |
| `tests/situation/test_blend.cpp` | 上のレイヤーが勝つ、既定値へ戻る、`linear` と `step`、遷移の途中の向き直し、試しの優先 |
| `tests/situation/test_load_check.cpp` | 各形式の読み込み、壊れた JSON、`SIT-C01`〜`C09`、知らない項目を保って書き戻す、書き出しに開発用の項目が入らない |
| `tests/situation/test_stage_plan.cpp` | `STG-INV-01`・`02`、手順の順、差分 (共通のシーンを残す)、解く手順 |
| `tests/situation/test_stage_director.cpp` | `STG-INV-03`〜`07`、使い回し (2 回目に読まない)、上限で捨てる、途中の失敗、今の状態の保存 → 読み直して同じ |
| `tests/situation/test_link.cpp` | 取り決めの往復 (送る口を差し替えて)、壊れた通・大きすぎる通・あふれ、`ack` |
| `tests/scene/test_scene.cpp` | `SceneGraph::for_each_scene` (空のシーンも mount 順に渡す) |

`ERGO_SITUATION_DEV` の有無で結果が変わるテストは、`dev_build()` で分かれて両方の形を見る
(配るビルドではピン留め・試し・上書き・再現が効かないこと)。

## 制約 / 先送り

- 準備を別のスレッドで行うことはしていない。境目ごとの時間の上限で分ける方法だけがある。
- 絵 (Pictor) と音 (Sonus) へ指示を当てる標準の役は無い。指示を出すところまでで、当てるのはホスト。
- 再現レシピを記録から自動で作ることはしていない (記録から作るのは定義と欲しいアセットの下書きまで)。
- 行き先の口とアセットの口には標準の実装が無い (ホストごとに違う)。
