# 記録・観察カード・区切り・定義の下書き (実装の設計)

- 作成: 2026-12-24
- 上位の設計: [`2026-12-23-situation-workflow.md`](2026-12-23-situation-workflow.md) (統合設計)。この文書はそのうち S2 を実装できる細かさで決める。
- 前の実装: [`2026-12-23-situation-tool-and-stage.md`](2026-12-23-situation-tool-and-stage.md) (コア・再現・つなぎ・Studio のタブ)
- タスク: [`../tasks/2026-12-24-situation-trace-observe.md`](../tasks/2026-12-24-situation-trace-observe.md)
- 例に出す場面 (夜の港) は架空のもの。

## 1. 作るもの

| # | 名前 | 何か | 置き場 |
|---|---|---|---|
| 1 | `ergo_situation_trace` | 記録の形・書き手・読み手。ゲームに (開発のときだけ) 入る | `src/situation/trace_*` |
| 2 | `ergo_situation_observe` | 語彙、観察カードの検査、区切り、条件の候補、定義と欲しいアセットの下書き、それらを通す分析。ゲームには入らない | `src/situation/` の 5 章の表 |
| 3 | `ergo_situation_cli` | 2 をファイルからファイルへ通すコマンド | `tools/situation_cli/` |
| 4 | `examples/situation_observe` | 架空の港を歩く台本を書き手に通して記録を作る例と、手で書いた観察カード、期待の出力 | `examples/situation_observe/` |

入れないもの: 画面を見るモデルを呼ぶ部分、Clio の解決、Studio のタブ、絵と音の適用役。

**決定的であること**が第一の性質になる。時計・乱数・ポインタの順・ファイルの並びの順を結果に入れない。並べ替えは必ず順位の決まる鍵で行い、
同点は「先に出たもの」か「名前の小さいもの」に決める。出力に作成日時も入れない。

## 2. 置き場とパス

分析が触れるファイルは全部、**置き場** (`--root` のフォルダ 1 つ) の下にある。設定・コマンドの引数・記録の中のパスは、置き場 (記録の中のパスは記録のフォルダ) からの
相対パスだけを受け取る。`..`・絶対パス・ドライブ名・`\`・制御文字を含むもの、リンクをたどると外へ出るものは、読まず・書かずに誤りを返す。

- 判定は再現の役が使っていたもの (`src/situation/stage_files.*`) と同じ。2 つのターゲットで使うので `contained_files.*` に名前を変え、コアのターゲットへ移す
  (外への依存は増えない。`<filesystem>` はコアの `load.cpp` が前から使っている)。写しを作ると、片方だけ直す事故が起きるため。
- 書き込みは一時ファイルに書いてから置き換える (`contained_write.*`、`ergo_situation_trace` の中)。

## 3. ファイルの形

### 3.1 記録 `ergo-situation-trace-v1`

記録 1 本はフォルダ 1 つ。`trace.jsonl` (1 行 1 JSON) と `shots/`。

```text
{"interval":120,"schema":"ergo-situation-trace-v1","unit":"tick","unit_ms":16.666666666666668}
{"facts":{"area.name":"harbor","clock.hour":22},"marks":{"route.step":3},"shot":{"file":"shots/00001840.png","hash":"fnv1a64:0f…"},"sound":{"buses":{"ambience":0.4},"events":["amb_harbor"]},"t":1840,"why":["interval","facts"]}
```

| 項目 | 中身 |
|---|---|
| 1 行目 `unit`・`interval`・`unit_ms` | 時刻の単位 (`tick` / `page`)、一定の間隔 (単位の数)、1 単位の長さ (`page` では無い) |
| `t` | 時刻。ホストの単位の数。前の行より大きい整数 (2^53 まで)。壁時計は書かない |
| `why` | 残した理由。`first` (最初の行)・`interval`・`facts` のうち当てはまるもの |
| `shot` | 画面の `file` (記録のフォルダからの相対パス) と、中身の `hash` |
| `facts` / `gone` | 前の行から変わった事実の値 / 無くなった事実の名前。最初の行は全部。変わっていなければ項目ごと無い |
| `sound` | 鳴っている音。`events` (イベント名、名前順・重複なし) と `buses` (バスごとの大きさ)。ホストが渡したときだけ |
| `marks` | ホストの目印 (頁の番号、チェックポイントの名前など、単調に進む値)。名前は、実行時にホストが同じ値を出す事実の名前 |

決めた細部:

- **行を残す時**: 最初の `record`、`t` が間隔の格子 (最初の `t` から `interval` ごと) に達した時、事実が前の行から変わった時。同じ `t` で重なれば 1 行に理由を 2 つ書く。
  目印だけが変わっても行は残さない (依頼の「一定の間隔と、事実が変わった時」のとおり)。
- 毎 tick 動く事実 (位置など) があると毎 tick の行になるので、`TraceOptions::trigger_facts` で行を残すきっかけの事実を絞れる。空なら全部。
- 間隔の既定は `tick` が 120 (60 Hz で 2 秒)、`page` が 1 (毎頁)。統合設計 3.2 のとおり。
- ハッシュは `fnv1a64:` + 16 桁。コアが前から持つ関数で、画面が変わったかを見るだけに使う (改ざんの検出には使わない)。
- `obs.` で始まる事実と目印の名前は観察のために空けておく。書き手は断り、読み手は誤りにする。
- 有限でない数 (NaN・無限大) の事実は JSON に書けないので、無いものとして扱う。
- 数は、読み直して同じ値になるいちばん短い桁で書く。鍵は名前順。
- 最後の行が途中で切れている記録 (強制終了) は、その行だけを捨てて警告にする。途中の行の壊れは誤り。
- 上限: 1 行 1 MiB、記録 64 MiB、10 万行、事実 1024 個。

### 3.2 観察カード `ergo-situation-observation-v1`

統合設計 3.1 の形。1 行 1 枚の `observations.jsonl` で届く。検査で見るもの:

| 項目 | 決まり |
|---|---|
| `schema`・`t`・`shot`・`observer` | 必須。`observer` は `kind`・`model`・`prompt` (どれも文字) |
| `shot_hash` | 見た画面のハッシュ。記録の行と違えば「古い画面のカード」として採らない。無ければ警告 (統合設計の本文にはあり、例の JSON には無いので、必須にしなかった) |
| `place.value`・`time.value`・`weather.value`・`activity.value` | 語彙の `place`・`time`・`weather`・`activity` の語 |
| `place.indoor` | 真偽 |
| `light.level`・`light.tone`・`light.source[]` | 語彙の `light_level`・`light_tone`・`light_source` |
| `subjects[]` | `kind` は語彙の `subject`、`count` は 1〜9999 の整数 (省ける)。16 件まで |
| `tension.value` | 0〜4 の整数 |
| `mood[]` | 語彙の `mood`、3 つまで |
| `sound_sources[]` | 語彙の `sound_source`、16 件まで |
| `ui` | 値はどれも真偽 |
| `confidence` | 鍵はカードの項目名、値は 0〜1。鍵が無い項目は「言っていない」であって「低い」ではないので、使える (1) とみなす |
| `note` | 文字。規則では使わない |

- 観察の項目 (`place` 以下) はどれも省ける。省いた項目は「見ていない」。
- 1 つでも駄目な項目があれば、**カードを丸ごと採らない**。返すのは駄目だった項目の全部と理由。
- 記録に無い `t`、行と違う `shot`、置き場の外を指す `shot` も採らない。同じ `t` の 2 枚目は採らない (先に書かれた方を使う)。
- 知らない項目は警告にとどめる (形に項目が足されたときに、古い検査が全部を落とさないため)。
- `other` は語彙に無くても通す。どのカードがどの項目で `other` と書いたかを、`note` と一緒に一覧へ出す (語彙に足すかは人が決める)。`none` は特別扱いしない (使うなら語彙に入れる)。

所見の符号:

| 符号 | 重さ | 何か |
|---|---|---|
| `OBS-C01` | 誤り | JSON として読めない、`schema` が違う |
| `OBS-C02` | 誤り | 語彙に無い値 |
| `OBS-C03` | 誤り | 型の違い |
| `OBS-C04` | 誤り | 範囲の外、数の上限を超えた |
| `OBS-C05` | 誤り | 必須の項目が無い |
| `OBS-C06` | 誤り | 記録と合わない (`t`・`shot`・`shot_hash`)、置き場の外を指すパス |
| `OBS-C07` | 誤り | 同じ `t` の 2 枚目 |
| `OBS-W01` | 警告 | 知らない項目 |
| `OBS-W02` | 警告 | `shot_hash` が無い |

### 3.3 語彙 `vocabulary.json`

正本は Clio。ここは読むだけ。

```json
{"schema": "clio-vocabulary-v1", "version": "1",
 "tags": [{"tag": "harbor", "groups": ["place"], "aliases": ["port"], "label": "港"}]}
```

- `groups` は `setting`・`place`・`time`・`weather`・`activity`・`light_level`・`light_source`・`light_tone`・`subject`・`mood`・`sound_source`。1 つの語が複数に入れる。
- カードの値は `tag` だけを受け取る。`aliases` は採らない (採ると、同じ場面が 2 つの値に割れる)。
- `label` は表示用の言葉。下書きの文に使い、無ければ `tag` を使う。知らない項目は読み飛ばす。

### 3.4 分析の設定 `ergo-situation-analysis-v1`

「どのレイヤーをどの事実で切るか」は、統合設計に置き場所が無かったので、ここで 1 ファイルに決める。

```json
{
  "schema": "ergo-situation-analysis-v1",
  "trace": "run-01/trace.jsonl", "cards": "run-01/observations.jsonl", "answers": "run-01/answers.json",
  "vocabulary": "vocabulary.json", "situation": "situation", "out": "out", "expected": "expected",
  "confidence": 0.5, "min_length": 240,
  "accept": {"inside": 0.9, "outside": 0.1},
  "markers": ["route.step"],
  "layers": [
    {"layer": "place", "facts": ["obs.place", "obs.time"], "condition_facts": ["area.name", "clock.hour"],
     "assets": ["sound.ambience", "sound.sfx", "sound.music", "look.preset"]},
    {"layer": "weather", "facts": ["obs.weather"], "idle": {"obs.weather": ["none", "clear"]}}
  ],
  "priority": 10, "license": ["owned", "cc0"],
  "bind": {"sound.ambience": {"channel": "sound", "key": "ambience.bed"}}
}
```

| 項目 | 既定 | 意味 |
|---|---|---|
| `confidence` | 0.5 | これより低い観察は境目と下書きに使わない |
| `min_length` | `interval` の 2 倍 | これより短い区間は前後へ寄せる。レイヤーごとに `min_length` で上書きできる (短い出来事のレイヤーは 0 にする) |
| `accept` | 0.9 / 0.1 | 条件が区間を「言い当てた」とみなす当たり具合の下限と上限 |
| `markers` | 記録にある目印の全部 (名前順) | 使ってよい目印と、試す順 |
| `layers[].facts` | — | このレイヤーを切る事実の組。`obs.*` とホストの事実を混ぜられる。`obs.ui.*` は書けない (誤り) |
| `layers[].condition_facts` | `facts` のうちのホストの事実。それも無ければ記録の事実の全部 | 条件の候補に使ってよい事実 |
| `layers[].idle` | 文字の `none` と真偽の `false` | 「何も起きていない」値。組が全部これなら定義の下書きを作らない (天気なしの区間など) |
| `layers[].assets` | `facts` に `obs.place` があれば 4 種全部、無ければ無し | このレイヤーから下書きを作るアセットの種別 |

### 3.5 出力

`out` の下に出す。`situations/` と `work/` は、そのままシチュエーションの置き場へ写せる並びにする。

| ファイル | 形 | 中身 |
|---|---|---|
| `analysis/observations.json` | `ergo-situation-observation-report-v1` | カードの数、採らなかったカードと項目ごとの理由、使わなかった低い観察 (人が確かめる印)、`other` の一覧 |
| `analysis/segments.json` | `ergo-situation-segments-v1` | レイヤーごとの区間 (`t0` 以上 `t1` 未満)、値の組、どの下書きに入ったか、寄せた短い区間の数 |
| `analysis/boundaries.json` | `ergo-situation-boundaries-v1` | 境目の一覧: 前後 2 枚の画面とハッシュ、変わった項目、答え、印、状態 |
| `analysis/conditions.json` | `ergo-situation-conditions-v1` | 下書きごとの条件の候補の全部と当たり具合、選んだもの、「仮」の印 |
| `analysis/missing_facts.json` | `ergo-situation-missing-facts-v1` | 足りない事実 |
| `situations/<id>.situation.json` | `ergo-situation-v1` | 定義の下書き |
| `situations/assets/<名前>.asset.json` | `clio-asset-request-v1` | 欲しいアセットの下書き。名前は `id` の `/` を `__` にしたもの |
| `work/<id>.json` | `ergo-situation-work-v1` | 開発用: 状態 (`draft`)、区間、根拠の画面、条件の作り方と当たり具合、項目ごとの一致 |

- 出力の先が、`set.json` を持つフォルダ (使っているシチュエーションの置き場) なら書かずに誤りにする。人が直した定義を下書きで潰さないため。写すのは人。
- 前の走行が残した余分なファイルは消さず、名前を警告に出す。

### 3.6 境目の答え `ergo-situation-boundary-answers-v1`

```json
{"schema": "ergo-situation-boundary-answers-v1", "answers": [
  {"id": "place@1840", "pair": ["fnv1a64:…", "fnv1a64:…"], "answer": "same", "note": "…"},
  {"id": "place@2400", "pair": ["fnv1a64:…", "fnv1a64:…"], "answer": "same", "decision": "remove"}
]}
```

- `answer` は `same` / `changed` / `unsure`。`same` は境目に印 (`mark: "same"`) を付けるだけで、**境目は消さない** (統合設計 3.2 の 5: 残すか消すかは人が決める)。
- `decision` は人の決定 `keep` / `remove`。`remove` のときだけ、両側をつないで区切りを出し直す。統合設計には決定を書く場所が無かったので、答えと同じファイルに置いた。
- `pair` は一覧に出した前後 2 枚のハッシュ。違えば、別の画面についての答えなので使わず、所見 (`ANS-C02`) に出す。知らない `id` は `ANS-C01`、形の誤りは `ANS-C03`、同じ `id` の 2 つ目は `ANS-C04`。
- 境目の `id` は `<レイヤー>@<t>`。答えを当てる前の境目に付くので、ほかの境目を消しても変わらない。

## 4. 規則

### 4.1 観察を事実の列にする

列の 1 目は記録の 1 行。行の受け持つ長さは次の行まで (最後の行は `interval` ぶん)。長さはこの単位で数える。

| 観察の事実 | 型 | 元 | `confidence` の鍵 |
|---|---|---|---|
| `obs.place`・`obs.time`・`obs.weather`・`obs.activity` | 文字 | 各 `value` | `place`・`time`・`weather`・`activity` |
| `obs.indoor` | 真偽 | `place.indoor` | `place` |
| `obs.light.level`・`obs.light.tone` | 文字 | `light` | `light` |
| `obs.tension` | 数 | `tension.value` | `tension` |

1. `confidence` が閾値より低い観察を外す (ちょうど閾値のものは使う)。
2. **行き来を寄せる**: 項目ごとに、使えるカードだけを時刻の順に並べる。前の 1 枚と次の 1 枚が同じ値で、自分だけ違うカードを「行き来」とみなす。
   行き来が続く所 (A B A B A) は、その並びの両端の 1 枚ずつを含めて 1 つにまとめ、多い方の値にそろえる。同数なら先に出た値。
   「前後 2 枚」は、統合設計 3.2 の 5 と同じく「前の 1 枚と次の 1 枚」と読んだ。2 枚以上続けて変わったものは行き来ではなく、短い区間として次で扱う。
3. 次の使えるカードまで値を持ち越す。最初の使えるカードより前の行は、最初の値で埋める (「見ていない」を境目にしない)。
4. ホストの事実は記録のとおり。寄せも持ち越しもしない (無くなった事実は「無い」という値)。

### 4.2 区切り

レイヤーごとに:

1. `facts` の値の組が前の行と違う行を境目にする。
2. `min_length` より短い区間を、短いものから (同じ長さなら前から) 隣へ寄せる。寄せる先は、値の組の同じ項目が多い方、同じなら長い方、同じなら前。
   値は寄せた先のものになる。隣り合う同じ組はつなぐ。区間が 1 つになったら終わる。
3. 答え (3.6) を当てる。`remove` の境目は、短い方の区間を長い方へ寄せる (同じ長さなら前へ)。その結果隣り合った同じ組もつなぐ。

`obs.ui.*` は列を作らず、設定に書くと誤りになるので、`ui` の出入りは境目にならない。

境目の確かめの組は、境目の前の区間の最後の画面と、後の区間の最初の画面。どちらかに画面が無い境目は `pair` が無く、確かめる数に入れない。
**確かめる境目の数** = 組があり、まだ答えの無い境目の数。

### 4.3 下書きにまとめる

同じレイヤーで値の組が同じ区間は、**1 つの下書き**にまとめる (同じ場面が 3 回出ても定義は 1 つ)。区間ごとに別の定義にすると、同じ条件を持つ定義が同じレイヤーに並び、
実行時に `id` の順でしか決まらない。統合設計は区間ごとの下書きと書いているが、2 案の元 (Fable 案 5.6 の 3) と 4.2 の「夜の港が 3 回出ても環境音は 1 つ」に合わせた。
どの区間がどの下書きに入ったかは `segments.json` と `work/` に残す。

`id` は値の組から作る。文字の値はそのまま、数は事実の名前の最後の語と値 (`tension-3`)、真偽は最後の語 (偽は `no-` を付ける) を `-` でつなぎ、使えない文字は `-` にする。
同じ語が続けば 1 つにする。空になればレイヤーの名前。ほかの下書きと重なれば `-2` から番号を付ける (先に出た区間が番号なし)。

### 4.4 条件の候補

「区間の中」は下書きに入った区間の全部、「外」は同じ記録の残り。当たり具合は、条件がコアの `evaluate` で**真**になる行の長さの割合 (不明は外れ)。

**1. 事実 (`facts`)**。使ってよい事実ごとに、中の値から述語を 1 つ作る。

| 値 | 述語 |
|---|---|
| 文字・真偽 | 中で長い順に、`accept.inside` に届くまで値を取る。1 つなら `eq`、8 つまでなら `in` (名前順)、それより多ければ作らない |
| 数 (1 種類) | `eq` |
| 数 (2 種類以上) | 中の最小以上・最大以下。中の値の間に外だけの値がはさまるとき (夜の 22 時〜4 時など) は、外の長さがいちばん長い隙間で折り返した「以下 または 以上」も作り、外で当たる割合の低い方を取る |

数では先に、中の値のうち外にもあるものを、短いものから、`accept.inside` を割らない限り外す (区間の端で、事実が見た目から 1〜2 行遅れることがあるため)。

外で 1 行も外れない述語 (区別に役立たない) は捨て、残り全部を `all` でつなぐ。統合設計 7 章の「事実の組をそのまま使う」にあたる。
述語が 16 を超えたら、外で当たる割合の低い 16 個にする。外が無い記録 (区間が 1 種類だけ) では、文字と真偽の `eq` だけを残す。

**1'. 減らした組 (`facts-min`)**。外で当たる長さが増えない限り、役に立たない述語から外したもの。人への提案として並べる。`facts` が `accept` に届かず、これが届くときだけ選ばれる。

**2. 目印 (`marker`)**。1 がどちらも `accept` に届かないとき。数の目印は、区間ごとに `[区間の最初の値, 次の区間の最初の値)`、最後の区間は「以上」。
記録の中で後ろへ戻る目印、区間の始まりと次の区間の始まりで進んでいない目印は使わない。文字の目印は、区間に出た値の `in`。
複数の区間は `any` でつなぐ。`accept` に届いたものだけを使い、必ず「仮」(`provisional: true`) を付ける。

**3. 足りない事実**。どれも届かないとき、定義には `when` を書かず (ピン留めでは使える。検査は `SIT-C07` の警告)、そのレイヤーの観察の値のうち、ほかの下書きと違うものを
「ホストに出してほしい事実」として一覧に載せる。どの下書き・どの区間のためかと、いちばん近かった条件の当たり具合を付ける。

### 4.5 定義の下書き

- `describe`: 区間に入る使えるカードから、項目ごとに多い値 (同数なら先に出た値)。`mood` は、カードの半分以上に出たものを多い順に 3 つまで (同数なら名前順)。`from.observations` はカードの数、
  `from.agree` は `place`・`time`・`weather`・`activity`・`tension` のうち書かれていた項目の「多い値と同じカードの割合」の平均 (小数 4 桁)。項目ごとの割合は `work/` に置く。
- `summary` は規則で組む文 (`夜の港。人 1、歩く、静か`)。言葉は語彙の `label`。`tags` は屋内・屋外、場所、時間帯、天気、雰囲気 (`other` と `none` を除く)。
- `priority` は設定の値、`needs` は 4.6 の下書き。`channels` は書かない (値は調整者が決める)。
- 下書きは、設定の `situation` の `set.json`・`keys.json`・`facts.json` と合わせて `check_set` に通す。誤りがあればコマンドは失敗で終わる。
  置き場に同じ `id` の定義があれば `conditions.json` に `exists: true` を付ける (上書きはしない)。
- `work/` のものと `describe` は `export_set` に入らない (今の書き出しの決まりのまま)。

### 4.6 欲しいアセットの下書き

`id` の頭は**下書きの `id` ではなく、観察の場所と時間帯** (`harbor-night`) にする。だから、別のレイヤーや別の下書きでも、同じ場所・時間帯なら同じ下書きを指す。
場所も時間帯も見えていないときだけ下書きの `id` を使う。中身は、それを指す全部の区間のカードから 1 回だけ作る。

| 種別 | いつ | `must` | `want` | `constraints` |
|---|---|---|---|---|
| `sound.ambience` | `sound_sources` の語のうち、カードの半分以上に出たもの (鳴り続けている) が 1 つでもある | 屋内・屋外、場所 | それらの語、時間帯、雰囲気 | `loop: true`、`min_seconds: 20` |
| `sound.sfx` (語ごとに 1 件) | 半分より少ないカードに出た語 (ときどき鳴る) | その語 | 屋内・屋外、場所 | `loop: false` |
| `sound.music` | 場所・時間帯・雰囲気のどれかがある | — | 場所、時間帯、雰囲気 | `loop: true` |
| `look.preset` | 光か場所・時間帯がある | — | 場所、時間帯、天気、光の明るさ・寄り・光源 | — |

- 統合設計は `sound_sources` を環境音と効果音のどちらにするかを決めていない。出ている割合で分けた。
- 音楽と絵は `must` を空にした。既にある実物を、場所の語が無いだけで全部落とさないため (点は `want` で付く)。
- `license` は設定の値を全部の `constraints` に入れる。`bind` は設定の値。既定は `sound.ambience` → `sound` / `ambience.bed`、`sound.sfx` → `sound` / `sfx.<語>`、
  `sound.music` → `sound` / `music.state`、`look.preset` → `look` / `preset`。
- 雰囲気と光源も、カードの半分以上に出た語だけを使う (1 枚だけの語で場面全体を言い表さない)。
- `evidence` は最初・真ん中・最後のカードの画面 (置き場からの相対パス)。効果音は、その語が書かれたカードから取る。`origin` は `vlm` (統合設計 4.2 のとおり。カードから作ったことを表す)。
- 語の `_` は `id` では `-` にする。

## 5. ソースの分け方

| ファイル (`src/situation/`) | 責務 | ターゲット |
|---|---|---|
| `contained_files` | 置き場の中のパスの解決と読み込み (前の `stage_files`) | `ergo_situation` |
| `contained_write` | 置き場の中へ、一時ファイル経由で書く | `ergo_situation_trace` |
| `json_text` | 数をいちばん短い桁で書く JSON (1 行・字下げ) | `ergo_situation_trace` |
| `trace_row`・`trace_writer`・`trace_reader` | 行の JSON・書き手・読み手 | `ergo_situation_trace` |
| `vocabulary`・`observation`・`analysis_config`・`boundary_answers` | 各ファイルの読み込みと検査 | `ergo_situation_observe` |
| `timeline` | 観察の列、行き来の寄せ、持ち越し (4.1) | 〃 |
| `segment` | 区切り、境目、答えの反映 (4.2) | 〃 |
| `predicate`・`condition_candidates` | 述語を作る / 当たり具合と選択 (4.4) | 〃 |
| `card_summary` | カードの集まりの多い値・割合・画面 | 〃 |
| `definition_draft`・`asset_draft` | 下書き (4.5・4.6) | 〃 |
| `analysis`・`analysis_report` | 全体の流れ / 出力の JSON | 〃 |

公開ヘッダは `include/ergo/situation/` の `trace.h`・`trace_writer.h`・`vocabulary.h`・`observation.h`・`analysis_config.h`・`segment.h`・`condition_candidates.h`・`drafts.h`・`analysis.h`。

依存: `ergo_situation_trace` → `ergo_situation`。`ergo_situation_observe` → `ergo_situation`・`ergo_situation_trace`。コアの依存は `ergo_common` だけのまま。
オプションは `ERGO_BUILD_SITUATION_TRACE` と `ERGO_BUILD_SITUATION_OBSERVE` (コマンドはこちらに付く)。`ERGO_MODULE_SET=mechanics` ではどちらも OFF。

`CLAUDE.md` は新しいツールを Studio のプラグインにすると決めているが、コマンド `ergo_situation_cli` は統合設計 7 章と依頼が名指ししているので単独の exe にした。
中身は全部ライブラリに置き、後で Studio のプラグインが同じ関数を呼べるようにする。

## 6. 記録の書き手

```cpp
class TraceWriter {
public:
    bool open(const std::string& root, const std::string& name, const TraceOptions& options, std::string& err);
    bool due(std::uint64_t t, const Facts& facts) const;        // 行を残す時か。ホストは真のときだけ画面を撮る
    bool record(const TraceMoment& now, std::string& err);      // 残す時でなければ何もせず真
    void close();
    bool is_open() const;  std::uint64_t rows() const;
};
```

- `<root>/<name>/trace.jsonl` を新しく作る。もうあれば断る (前の記録を消さない)。
- 画面はホストが渡す: PNG のバイト列 (書き手が `shots/<t を 8 桁>.png` に書く) か、記録のフォルダの中に置いたファイルの相対パス (書き手は読んでハッシュを取るだけ)。
  どちらも PNG の先頭 8 バイトを確かめる。画像のライブラリは使わない。画面が無い行も書ける。
- 行は書くたびに流す (途中で落ちても、それまでの記録が残る)。
- `ERGO_SITUATION_DEV` の無いビルドでは `open` が必ず失敗し、フォルダもファイルも作らない。`due` は偽、`record` は失敗。

## 7. コマンド

```text
ergo_situation_cli --root dir [--config file] [--trace file] [--cards file] [--answers file] [--out dir]
ergo_situation_cli --check [--root dir] [--config file] …
```

- `--check` だけのときの `--root` は、ビルドしたソースツリーの架空の例。書き出すときは `--root` を必ず書く (うっかりソースツリーへ書かないため)。`--config` の既定は `analysis.json`。`--trace` などは設定のパスを上書きする。
- `--check` は何も書かず、出力を設定の `expected` のフォルダと比べる (足りない・余分・中身の違いを 1 件ずつ出す)。改行の違い (CRLF) だけは違いとみなさない
  (リポに `.gitattributes` が無く、Windows の取り出しで変わりうるため)。
- 標準出力に、カードの数 (採った・採らなかった)、区間、境目、**確かめる境目の数**、下書き、「仮」の条件、足りない事実、アセットの数を出す。
- 終了コード: 0 = できた・差 0、1 = 誤りか差がある、2 = 引数の誤り。採らなかったカードがあるだけでは失敗にしない (数と理由は出す)。

## 8. テスト

| 置き場 | 見ること | 受入条件 |
|---|---|---|
| `tests/situation/test_trace.cpp` | 同じ入力で同じバイト列、行を残す時と理由、差分と `gone`、音・目印、バイト列とファイルの画面、置き場の外の画面、上書きしない、切れた最後の行、配るビルドで何も作らない | U-1・U-8・U-9 |
| `tests/situation/test_observation.cpp` | 語彙に無い値・型・範囲・必須・記録との食い違い・重複、`other`、低い `confidence`、知らない項目 | U-2 |
| `tests/situation/test_segment.cpp` | 決定的、閾値、行き来、短い区間、`ui`、ホストの事実なし、レイヤーごと、境目の組、答えの印・古い答え・人の決定 | U-3・U-4・U-7 |
| `tests/situation/test_condition_candidates.cpp` | 手計算の当たり具合、折り返しの範囲、減らした組、目印と「仮」、戻る目印、足りない事実 | U-5 |
| `tests/situation/test_drafts.cpp` | `check_set`、`describe` と `agree`、書き出しに入らない、アセットの形、複数の区間が同じ下書きを指す | U-6・U-10 |
| `tests/situation/test_analysis.cpp` | フォルダを通した走行、2 回で同じバイト、カードの順を変えても同じ、置き場の外の各パス、使っている置き場へ書かない | U-3・U-7・U-8 |
| `situation_cli_check` (CTest) | `ergo_situation_cli --check` | U-11 |
| `example_situation_observe_check` (CTest) | 台本から作り直した記録が、置いてある記録とバイト一致 | U-1 |

## 9. 決めずに置いたこと

- 記録の穴 (ホストが記録を止めていた間) の扱い。今の記録には穴を表す行が無いので、続いているものとして数える。
- `ui` で題名の画面や戦闘を分けること (統合設計 8 章の 7、人が決める)。今は「`ui` では切らない」だけ。
- 出力をシチュエーションの置き場へ写す操作 (Studio の仕事)。
- 音の状態 (`sound`) を区切りと条件に使うこと。今は記録に残すだけで、観察するモデルへの文脈になる。
