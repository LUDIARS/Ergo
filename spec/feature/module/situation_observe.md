# 記録からの切り出し (`ergo_situation_trace` / `ergo_situation_observe` / `ergo_situation_cli`)

[`ergo_situation`](situation.md) の開発用の付随ターゲット。遊んだ記録から場面 (シチュエーション) の候補を**規則だけ**で切り出し、
定義の下書き・条件の候補・足りない事実の一覧・欲しいアセットの下書きを出す。

```text
ゲーム ──(TraceWriter)──> 記録 ──(人か、画面を見るモデル)──> 観察カード ──┐
                          └──────────────────────────────────────────┴─> ergo_situation_cli ─> 下書きと一覧
```

- 画面を見るモデルを呼ぶ部分は無い。観察カードは「ファイルで届くもの」で、誰が書いたかを区別しない。
- **同じ記録と同じカードからは、毎回同じバイト列の結果が出る。** 時計・乱数・ネットワークを使わない。モデルの答えの揺れは、カードのファイルに閉じ込める。
- `ergo_situation_trace` の書き手は `ERGO_SITUATION_DEV` の無いビルド (配るビルド) では何も作らない。`ergo_situation_observe` はゲームにリンクしない。
- 設計の経緯と、決めた細部の理由は [`spec/plan/2026-12-24-situation-trace-observe.md`](../../plan/2026-12-24-situation-trace-observe.md)、
  例は [`examples/situation_observe/`](../../../examples/situation_observe/README.md)。

## 必要なデータ

どのファイルも 1 つの**置き場**の下にあり、パスは置き場からの相対。外へ出るパスは、リンクをたどった結果も含めて、読まず・書かずに誤りにする。

| ファイル | 形 | 誰が書くか |
|---|---|---|
| `<記録>/trace.jsonl`・`<記録>/shots/*.png` | `ergo-situation-trace-v1` | ゲーム (`TraceWriter`) |
| 観察カード (1 行 1 枚) | `ergo-situation-observation-v1` | 人か、画面を見るモデル |
| 語彙 | `clio-vocabulary-v1` | Clio (ここは読むだけ) |
| 分析の設定 | `ergo-situation-analysis-v1` | 人 |
| シチュエーションの置き場 (`set.json`・`keys.json`・`facts.json`) | [situation.md](situation.md) | 人 |
| 境目の答え (無くてもよい) | `ergo-situation-boundary-answers-v1` | 人か、画面を見るモデル |

### 記録

```text
{"interval":120,"schema":"ergo-situation-trace-v1","unit":"tick","unit_ms":16.666666666666668}
{"facts":{"area.name":"harbor","clock.hour":22},"marks":{"route.step":3},"shot":{"file":"shots/00001840.png","hash":"fnv1a64:0123456789abcdef"},"sound":{"buses":{"ambience":0.4},"events":["amb_harbor"]},"t":1840,"why":["interval","facts"]}
```

- 1 行目が見出し、2 行目からが時刻ごとの行。行が残るのは、最初・一定の間隔・事実が変わった時 (`why`)。
- `facts` は前の行から変わった分、`gone` は無くなった事実。`marks` は単調に進む目印で、名前は実行時にホストが出す事実の名前。
- `obs.` で始まる名前は観察のために空けてある。上限は 10 万行、64 MiB、事実 1024。

### 観察カード

```json
{"schema": "ergo-situation-observation-v1", "t": 1840, "shot": "shots/00001840.png", "shot_hash": "fnv1a64:0123456789abcdef",
 "observer": {"kind": "hand", "model": "none", "prompt": "obs-1"},
 "place": {"value": "harbor", "indoor": false}, "time": {"value": "night"}, "weather": {"value": "clear"},
 "light": {"level": "dim", "source": ["street_lamp", "moon"], "tone": "cool"},
 "subjects": [{"kind": "person", "count": 1}], "activity": {"value": "walk"}, "tension": {"value": 1},
 "mood": ["quiet"], "sound_sources": ["waves"], "ui": {"menu": false},
 "confidence": {"place": 0.9, "time": 0.6}, "note": "規則では使わない"}
```

1 行に 1 枚 (上は読みやすく折ったもの)。必須は `schema`・`t`・`shot`・`observer`。値は語彙の `tag` で書く (`aliases` は採らない)。`other` はいつでも書ける。
駄目な項目が 1 つでもあるカードは丸ごと採らず、駄目だった項目の全部を返す。

| 符号 | 重さ | 何か |
|---|---|---|
| `OBS-C01` | 誤り | JSON として読めない、`schema` が違う |
| `OBS-C02` / `C03` / `C04` | 誤り | 語彙に無い値 / 型の違い / 範囲の外 |
| `OBS-C05` | 誤り | 必須の項目が無い |
| `OBS-C06` | 誤り | 記録と合わない (`t`・`shot`・`shot_hash`)、記録の外を指すパス |
| `OBS-C07` | 誤り | 同じ `t` の 2 枚目 |
| `OBS-W01` / `W02` | 警告 | 知らない項目 / `shot_hash` が無い |

ほかの符号: 記録 `TRC-*` (`trace.h`)、答え `ANS-*` (`segment.h`)、設定 `CFG-C01`、語彙 `VOC-C01`、パス `PTH-C01` (置き場の外)・`PTH-C02` (読めない)。

### 分析の設定

```json
{"schema": "ergo-situation-analysis-v1",
 "trace": "run-01/trace.jsonl", "cards": "run-01/observations.jsonl", "answers": "run-01/answers.json",
 "vocabulary": "vocabulary.json", "situation": "situation", "out": "out", "expected": "expected",
 "confidence": 0.5, "min_length": 240, "accept": {"inside": 0.9, "outside": 0.1}, "markers": ["route.step"],
 "layers": [
   {"layer": "place", "facts": ["obs.place", "obs.time"], "condition_facts": ["area.name", "clock.hour"],
    "assets": ["sound.ambience", "sound.sfx", "sound.music", "look.preset"]},
   {"layer": "weather", "facts": ["obs.weather"], "idle": {"obs.weather": ["none", "clear"]}}]}
```

- `layers[].facts` に書けるのは、ホストの事実と `obs.place`・`obs.time`・`obs.weather`・`obs.activity`・`obs.indoor`・`obs.light.level`・`obs.light.tone`・`obs.tension`。
- `idle` は「何も起きていない」値で、下書きを作らない (既定は文字の `none` と真偽の `false`)。
- `min_length` の既定は記録の `interval` の 2 倍。レイヤーごとにも書ける。

## 規則

**観察を列にする**。`confidence` が `confidence` の設定より低い観察は使わない (書いていない項目は 1 とみなす)。前後の 1 枚ずつが同じ値で自分だけ違うものは、
多い方の値に寄せる。次のカードまで値を持ち越し、最初のカードより前は最初の値で埋める。ホストの事実は記録のまま。`ui` は列にならないので、メニューの開閉では切れない。

**切る**。レイヤーごとに、`facts` の値の組が変わる行が境目。`min_length` より短い区間は、値がより多く同じ・より長い・前、の順で隣へ寄せる。
ホストの事実が 1 つも無い記録でも、`obs.*` だけで切れる。

**境目を確かめる**。`analysis/boundaries.json` が前後 2 枚の組を出す。答えのファイルの `same` は印を付けるだけで、境目は消えない。
消すのは人の `decision: "remove"` だけ。答えは画面のハッシュと一緒に読み、画面が変わっていれば使わない。

**まとめる**。同じレイヤーで値の組が同じ区間は 1 つの下書きになる。

**条件**。次の順で候補を作り、区間の中で真になる時間の割合が `accept.inside` 以上、外で `accept.outside` 以下の最初のものを `when` に使う。評価は実行時と同じ `evaluate` で行う。

| 作り方 | 中身 |
|---|---|
| `facts` | 区別に役立つ事実の全部を `all` でつないだもの |
| `facts-min` | 外で真になる時間を増やさずに減らしたもの (提案) |
| `marker` | 目印の範囲。ゲームの順番が変わると合わなくなるので、必ず `provisional: true` (仮) |

どれも届かなければ `when` を書かず、観察の値を `analysis/missing_facts.json` に「ホストに出してほしい事実」として載せる。

**アセット**。下書きの頭は観察の場所と時間帯 (`harbor-night/ambience`) なので、何度出てきても、別のレイヤーからでも、同じ場面は同じ下書きを指す。

## 出力

`<out>` の下に `analysis/` (`observations`・`segments`・`boundaries`・`conditions`・`missing_facts` の JSON)、`situations/<id>.situation.json`、
`situations/assets/<名前>.asset.json` (`clio-asset-request-v1`)、`work/<id>.json` (開発用の根拠と状態) を書く。
下書きは `check_set` に通してから書く。`set.json` のあるフォルダ (使っている置き場) には書かない。写すかどうかは人が決める。

## コマンド

```bash
ergo_situation_cli --root <置き場> [--config analysis.json] [--trace f] [--cards f] [--answers f] [--out d]
ergo_situation_cli --check                 # ソースツリーの架空の例を通し、置いてある期待の出力と比べる
ergo_situation_cli --check --root <置き場>  # 自分の置き場の `expected` と比べる (何も書かない)
```

採ったカードと採らなかったカードの数、境目の数と確かめる境目の数、下書き・仮の条件・足りない事実・アセットの数を標準出力へ、所見を標準エラーへ出す。
終了コードは 0 = できた・差 0、1 = 誤りか差がある、2 = 引数の誤り。

## テスト

| 置き場 | 見ること |
|---|---|
| `tests/situation/test_trace.cpp` | 同じ入力で同じバイト列、行を残す時、置き場の外、配るビルドで何も作らない、読み戻し、壊れた記録 |
| `tests/situation/test_observation.cpp` | カードの検査の符号と項目、語彙 |
| `tests/situation/test_segment.cpp` | 閾値、行き来、短い区間、`ui`、ホストの事実なし、境目の組、答え |
| `tests/situation/test_condition_candidates.cpp` | 手計算の当たり具合、折り返す範囲、目印と仮、足りない事実 |
| `tests/situation/test_drafts.cpp` | `check_set`、`describe`、書き出しに入らない、アセットの形、共有 |
| `tests/situation/test_analysis.cpp` | フォルダを通した走行、決定的、置き場の外を読まない・書かない |
| `situation_cli_check` | `ergo_situation_cli --check` |
| `example_situation_observe_check` | 例の台本から作り直した記録が、置いてあるものとバイト一致 |

## 制約 / 先送り

- 記録の穴 (ホストが記録を止めていた間) を表す行は無い。続いているものとして数える。
- 音の状態 (`sound`) は記録に残すだけで、区切りと条件には使わない。
- 音の大きさや画面の中身は読まない。ハッシュは画面が変わったかを見るだけで、改ざんの検出には使えない。
