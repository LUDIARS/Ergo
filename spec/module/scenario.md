# ergo_scenario モジュール定義

> 初版: 2026-12-20。ANA (Agent-Native Architecture) 段階導入の Track B。
> 裏側 (エージェント / CI) の統合検査: 試遊中に 1 キーで「いまの場面」をシナリオとして書き出し、
> 後のビルドで同じ入力を再生して、モジュールをまたいだイベントの食い違いを最初の 1 件で示す。

## 概要

単体テストは各モジュールを切り離して検査するので、モジュール間のタイミングのずれ
(着地判定が 1 tick 遅れて、音・見た目・スコアがばらばらの tick で鳴る、など) を見逃す。
`ergo_scenario` はゲームの入力とイベントを記録し、`ergo-scenario-v1` の JSON に書き出し、
再生検証モードで同じ入力を与えて、記録したイベント列と新しいビルドのイベント列を比べる。

- **記録**: `ScenarioRecorder` が入力のリングバッファ (直近 N tick)、イベントの記録、
  一定間隔の状態スナップショット (キーフレーム) を持つ。ホストが 1 つのキーに
  `capture()` を割り当てれば、その場面がシナリオになる
- **再生検証**: `run_replay()` がシナリオの初期状態と乱数の種から対象を作り直し、記録した入力を
  1 tick ずつ与える。対象のイベントは記録用のシンクにだけ届く (**副作用を切る**: 音を鳴らす・
  スコアを保存するといった本物の出口は再生検証では繋がない)
- **比較**: `pre_roll_ticks` を過ぎた後のイベントを (tick, module, event, value) の順に比べ、
  最初の食い違いを `tick` / `module` / `expected` / `got` の JSON で返す

ゲームを知らない層で、ゲームは `IReplayTarget` (作り直しと 1 tick) を実装して乗る。
Track A のホットモジュール (`ergo_hot_api.h`) は `buttons` / `axis` / `random_u32` / `emit` を
ホストが供給するので、そのホストが `IReplayTarget` を実装すればそのまま再生検証できる。

## カテゴリ

システム

## 所属ドメイン

observability (実行中のアプリの観測と調整)

## 必要なデータ

`ergo-scenario-v1` (UTF-8 の JSON。キーの順は書き出し側が固定する):

```json
{
  "schema": "ergo-scenario-v1",
  "seed": 12345,
  "start_tick": 600,
  "end_tick": 700,
  "pre_roll_ticks": 30,
  "initial_state": { "y": 4.0, "vy": 0.0 },
  "inputs": [ { "tick": 601, "buttons": 1, "axes": [0, 0, 0, 0] } ],
  "expected": { "events": [ { "tick": 640, "module": "physics", "event": "landed", "value": 0 } ] }
}
```

| キー | 意味 |
|---|---|
| `seed` | `start_tick` 時点のホストの乱数の状態 (64 bit で状態がすべて表せる生成器を前提)。10 進の文字列でも数値でもよい (2^53 を超える値は文字列で書く) |
| `start_tick` | `initial_state` を取った tick。再生は `start_tick + 1` から |
| `end_tick` | 記録した最後の tick。再生はここまで (入力もイベントも無い tick が末尾に続いても、そこまで回す) |
| `pre_roll_ticks` | 再生はするが比べない最初の tick 数 (直前の出来事の余波を比べない) |
| `initial_state` | ゲームが書き出した状態 (中身はゲームが決める JSON の値) |
| `inputs` | tick ごとの入力 (`buttons` はビット列、`axes` は 4 本)。載っていない tick は入力なし (0) |
| `expected.events` | 記録したビルドが出したイベント (`start_tick + pre_roll_ticks` より後だけ) |

書き出しは同じシナリオなら常に同じバイト列になる: キーの順は上の表のとおり、入力とイベントは 1 行に 1 件、
数値は読み戻して同じ値になる最短の 10 進 (整数部は指数にしない)、`initial_state` のキーは辞書順。
読み取りは `end_tick > start_tick + pre_roll_ticks`、入力の tick は (`start_tick`, `end_tick`] で増加、
イベントの tick は (`start_tick + pre_roll_ticks`, `end_tick`] で減らない、を検査する。

## 依存

- `ergo_common` (JSON)
- オプション `ERGO_BUILD_SCENARIO` (既定 **OFF**。オプトイン)

## 作業

### 入力

- `ScenarioRecorder::record_tick(tick, input)` / `record_event(event)`: 毎 tick ホストが呼ぶ
- `ScenarioRecorder::record_keyframe(tick, seed, state)`: `keyframe_interval` tick ごとにホストが呼ぶ
  (`wants_keyframe(tick)` で判定)
- `ScenarioRecorder::capture(pre_roll_ticks)`: 1 キーで呼ぶ。入力のリングが覆う範囲で最も古い
  キーフレームから今までをシナリオにする
- `run_replay(scenario, target)`: 再生検証

### 出力

- `write_scenario()` / `read_scenario()`: `ergo-scenario-v1` の JSON (読み取りは形を検査し、
  理由付きで断る)
- `ReplayResult` と `replay_result_json()`:

```json
{"schema":"ergo-scenario-result-v1","ok":false,"compared":12,
 "first_diff":{"tick":640,"module":"physics",
               "expected":{"tick":640,"module":"physics","event":"landed","value":0},
               "got":{"tick":640,"module":"visual","event":"dust","value":0}}}
```

`expected` / `got` の片方は、相手側にイベントが残っていなければ `null`。`tick` / `module` は
2 つのうち早い tick のもの (同じ tick なら expected 側)。

### タスク

- 記録は固定長のリングで、試遊を何時間続けても記憶は増えない
- 比較は `tick` の昇順に並べた列を先頭から 1 件ずつ (同じ tick の中は出た順)。`value` は 1e-9 まで同じとみなす
- 再生は決定的であることを前提にする (同じ初期状態・種・入力なら同じイベント)。
  浮動小数の計算はビルド構成をそろえる (FMA の縮約などで結果が変わりうる)

## テスト

- `test_scenario_input_ring`: 容量を超えると古い入力から捨てる・範囲の取り出し
- `test_scenario_json`: 書いて読むと同じ・不正な JSON の拒否 (schema 違い・必須キー欠け・型違い)・
  2^53 を超える種
- `test_scenario_replay`: 比較 (一致・欠け・余分・値の違い・pre-roll の除外)・結果の JSON・
  記録 → capture → 再生が一致すること
- `test_scenario_landing_sync` (必須の回帰テスト **`LandingSync_OneTickShift_AudioVisualScore`**):
  着地ゲーム (`tests/scenario/landing/`: physics / audio / visual / score の 4 モジュール) で、
  着地判定を 1 tick ずらしたビルドが **各モジュールの単体の検査はすべて通り、統合
  (記録済みシナリオ `tests/scenario/data/landing_sync.scenario.json` の再生) では落ち**、
  最初の食い違いの tick / module / expected / got を JSON で出すこと。正しいビルドでは
  再生が一致し、記録し直すと記録済みのファイルと 1 バイトも違わないこと
  - 着地判定のずれは物理の設定 `landing_detect_delay_ticks` (0 = 正しいビルド、1 = 1 tick 遅れ) で作る
  - 記録済みシナリオは `scenario_landing_record <出力先>` で書き直せる (台本どおりの 400 tick を
    容量 300 tick のリングで記録し、最後の tick で capture。種は 2^53 を超えるので文字列で書かれる)
  - `tests/scenario/data/.gitattributes` で LF に固定する (Windows の checkout でもバイト列が変わらない)
