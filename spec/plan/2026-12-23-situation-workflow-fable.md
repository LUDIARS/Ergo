# シチュエーションの定義から絵と音を決めるワークフロー (設計・初稿)

> **初稿・レビュー前。** 親セッション (Fable) が書いた設計案。Neon のレビューを受けてから統合版に改訂する。
> 人が承認するまで正本扱いしない。
>
> - 依頼と決まったこと: [`spec/tasks/2026-12-23-situation-workflow.md`](../tasks/2026-12-23-situation-workflow.md)
> - 進め方: 設計 → Neon のレビュー → 統合 (neco 2026-12-23)

## 1. 結論

- 「シチュエーション」を、ホストに依らない 1 つのデータ文書 (`ergo-situation-v1`) として新設する。
  条件 (いつ成り立つか) と表現 (絵と音の値) とアセット枠 (Clio が埋める) を同じ文書に持つ。
- 置き場所は Ergo。新しいモジュール `ergo_situation` と、Ergo Studio の `situation` プラグインを足す。
  Sonus・Pictor・Clio (LUDIARS/Clio) は変更しない。3 つとも今ある公開の入口だけで足りる (§5.12)。
- 流れは 4 段: **分析** (試遊の記録を区間に分ける) → **切り出し** (下書きと根拠を作り、Clio が枠を埋める) →
  **調整依頼** (絵と音の調整者に渡す。人間にも AI にも出せる) → **組み込み** (実行中のゲームが条件を見て切り替える)。
- 分析の入力は `ergo_scenario` でも `ergo_scene` でもなく、中立の記録 (`ergo-situation-trace-v1`) にする。
  Ergo のシーン文書を使わないホストでも乗れるようにするため。Ergo のモジュールからは付随ターゲットで記録を作る。
- 速さは次の 5 つで出す。
  1. 調整者は空からではなく、Clio が埋めた下書きから始める。
  2. 場面は「固定」と「場面へ移動」で、試遊し直さずに呼び出す。
  3. 値は実行中のゲームへ 1 キーずつ送り、定義ファイルは作り直さずに読み直す。
  4. 絵の調整者と音の調整者は同じシチュエーションを同時に触れる (チャンネルごとに状態を分ける)。
  5. 下書きのままでもゲームに反映される。未調整の時間は検査の数字 (被覆率) で見える。

## 2. 依頼の解釈 (違うと思えば指摘すること)

| 依頼の語 | 解釈 |
|---|---|
| シチュエーション | ゲームのある状態に付けた名前。「夜の街」「戦闘中」「瀕死」など。条件で判定でき、絵と音の決まりが付く |
| シチュエーションの定義を元にグラフィックやサウンドを定義する | 定義 1 件につき、絵の値と音の値を 1 か所に書く。ゲーム側はシチュエーションが変わったことだけを見て、絵と音を切り替える |
| ゲームプレイやシーングラフからシチュエーション分析 | 試遊中の出来事と、シーンの組み立て (どのシーンが載っているか、どのまとまりが有効か) の変化から、プレイを区間に分ける |
| 切り出して調整者に投げる | 区間の代表場面を、あとから呼び出せる形 (画面・戻り方・条件) にして、絵と音の担当に依頼として渡す |
| Clio による自動アセット割り当て | シチュエーションのタグから、`ergo_resource` (Clio の採点の C++ 移植) が音・ルックの候補を選んで枠を埋める |
| 高速にインテグレーション | 調整した値がビルドし直さずにゲームへ入り、確定までの手数が少ないこと |

「シーングラフ」は Ergo の `ergo_scene::SceneGraph` と `ergo_cast::Scene` を第一に指すと読む。
ただしホストがそれらを使っていない場合もあるので、設計上は「ホストが名前付きの事実として出す、場面の組み立ての状態」に広げる。

## 3. 既にあるもの

| 役目 | 既にあるもの | この設計での使い方 |
|---|---|---|
| 絵の値をゲームに出す | `ergo_bind` の変数、`lookdev` プラグインの取り決め (`look.<項目>`・`look.apply`・`look.preset`・`look.capture_request`) | 絵のチャンネルのキーは `look.*` の変数名にそろえる。撮影もこの取り決めを使う |
| 絵のパイプライン | Pictor のプロファイル JSON (`post_process` とそのパラメータ)、ホットリロード | ホストが `look.*` を Pictor の値へ写す。Pictor は Ergo を知らないまま |
| 音の値 | Sonus の音楽 State と遷移ルール表、スナップショット、パラメータ、バス音量 (`snd_set_music_state`・`snd_apply_snapshot`・`snd_set_param_global`・`snd_set_bus_volume`) | 音のチャンネルの標準キーをこれらに対応させる |
| 音の調整 | `sonus` プラグイン (ライブリンク、ミキサー、上書きの一覧) | 上書きの一覧を「このシチュエーションに取り込む」の元にする |
| 試遊の記録 | `ergo_scenario` (入力・出来事・状態のキーフレーム、再生検証) | 出来事の出どころと、場面へ戻る方法の 1 つ。切り替えの出来事を流して回帰検査に載せる |
| 場面の組み立て | `ergo_scene::SceneGraph` (載っているシーン)、`ergo_cast::Scene` (まとまりの有効・無効)、`ergo_blackboard` (名前付きの値) | 事実の出どころ |
| アセットの自動選択 | `ergo_resource` (マニフェスト + Clio と同じ重みの採点) | 枠ごとの候補と自動選択 |
| 依頼と通知 | Concordia の `POST /v1/chat` (lookdev の投稿と同じ経路)、`POST /v1/delegation/invoke` | 人間への通知と AI への委託 |
| LLM の任意利用 | `vfx-suggest` の `ERGO_VFX_BACKEND` (無ければ LLM なしで動く) | 名前とタグの案に同じ仕組みを使う |

「シチュエーション」を表すデータは、Ergo・Sonus・Pictor・Clio のどこにも無い。

## 4. 比較した案

### 4.1 定義をどこに持つか

| 案 | 内容 | 判断 |
|---|---|---|
| A. 命名規約でそろえる | lookdev のプリセット名と Sonus の State 名を同じ名前にし、ゲームが名前で両方を引く | 不採用。条件と根拠 (どの場面か) を置く場所が無い。分析の結果も Clio の候補も載せられない。2 つのツールの名前が食い違っても気づけない |
| **B. ホスト非依存の定義文書 + チャンネル** | 定義は Ergo の文書。絵と音は「チャンネル」で、値を当てるのは差し替えられる適用役 | **採用**。Sonus と Pictor を変えずに済み、どちらも無いビルドでも定義と分析が動く |
| C. Sonus と Pictor の側に概念を持たせる | Sonus のプロジェクトと Pictor のプロファイルにシチュエーションの節を足す | 不採用。Sonus は契約が凍結中、Pictor は Ergo に依存しない取り決め。同じ概念が 2 か所に分かれる |

### 4.2 条件の書き方

| 案 | 判断 |
|---|---|
| **宣言的な述語 (事実の名前・比較・all / any / not)** | **採用**。分析が条件を機械的に作れ、検査 (到達できない・重なる) ができ、調整者が読める |
| スクリプト (式・コード) | 不採用。分析が条件を逆算できず、重なりの検査ができない |

### 4.3 分析の入力

| 案 | 判断 |
|---|---|
| `ergo_scenario` の記録を直接読む | 不採用。シナリオは入力と出来事が主で、場面の組み立ての状態を tick ごとに持たない。再生の対象 (`IReplayTarget`) を実装したホストに限られる |
| **中立の記録 `ergo-situation-trace-v1`** | **採用**。事実の変化・出来事・画面・戻り方を 1 行ずつ持つ。`ergo_scenario`・`ergo_scene`・`ergo_cast`・`ergo_blackboard` からは付随ターゲットで作り、それらを使わないホストは自分で書く |

### 4.4 定義ファイルの単位

| 案 | 判断 |
|---|---|
| 1 ゲーム 1 ファイル | 不採用。絵と音の調整者が同時に保存すると衝突する。差分が読みにくい |
| **1 シチュエーション 1 ファイル + 一式の設定 1 ファイル** | **採用**。保存はチャンネル単位の部分書き換え (§5.10) で、別のチャンネルの値を壊さない |

## 5. 推奨案の詳細

### 5.1 用語

| 語 | 意味 |
|---|---|
| 事実 (fact) | ホストが出す名前付きの値 (bool・数・文字列)。例: `scene.mounted.city` = true、`bb.player_hp` = 12 |
| 出来事 (event) | `(tick, module, event, value)`。`ergo_scenario` の出来事と同じ形 |
| シチュエーション | 条件・表現・アセット枠・根拠を持つ 1 件の定義 |
| レイヤー | 同時に 1 件だけ有効になる組。例: `base` (場所) の上に `overlay` (戦闘中、瀕死) |
| チャンネル | 表現の系統。標準は `look` (絵) と `sound` (音)。ホストが足せる |
| 表現 | チャンネルごとの「キー → 値」。有効なシチュエーションの表現を、レイヤーの順に重ねたものがゲームに当たる |
| 枠 (slot) | 「この種類のアセットが要る」という宣言。Clio の候補と、選ばれた 1 件を持つ |
| 根拠 (evidence) | そのシチュエーションを切り出した元。画面、tick の範囲、戻り方 |
| 戻り方 (locator) | その場面へ戻るための、ホストが決める JSON。Ergo は中身を解釈しない |
| 調整者 | チャンネルの値を決める人または AI |

### 5.2 定義 (`ergo-situation-v1`)

一式は 1 つのフォルダに置く。

```
situations/
  set.json                    一式の設定 (ergo-situation-set-v1)
  facts.json                  事実の宣言 (ergo-situation-facts-v1)
  <id>.situation.json         シチュエーション 1 件 (ergo-situation-v1)
  evidence/<id>/              根拠の画面
  proposals/                  AI の提案 (ergo-situation-proposal-v1)
```

シチュエーション 1 件:

```json
{
  "schema": "ergo-situation-v1",
  "id": "city-night",
  "name": "夜の街",
  "tags": ["outdoor", "night", "city"],
  "layer": "base",
  "priority": 10,
  "when": { "all": [
    { "fact": "scene.mounted.city", "op": "eq", "value": true },
    { "fact": "world.daytime", "op": "eq", "value": "night" }
  ] },
  "transition": { "in_ms": 400 },
  "channels": {
    "look":  { "status": "draft", "values": { "look.exposure": 0.8, "look.bloom.intensity": 0.35 } },
    "sound": { "status": "draft", "values": { "music.state": "Explore", "snapshot.Outdoor": 1.0, "param.tension": 0.2 } }
  },
  "slots": [
    { "id": "bgm", "kind": "sound.music", "want": ["calm"], "bind": { "channel": "sound", "key": "music.state" },
      "candidates": [ { "ref": "music:Explore", "score": 22 }, { "ref": "music:Town", "score": 12 } ],
      "chosen": "music:Explore", "chosen_by": "clio" }
  ],
  "evidence": {
    "trace": "run-2026-12-23.trace.jsonl",
    "ticks": [600, 1840],
    "shots": ["evidence/city-night/0.png"],
    "locator": { "scenario": "city-night.scenario.json" }
  }
}
```

| キー | 規則 |
|---|---|
| `id` | 英小文字・数字・`-`、64 字まで。ファイル名と一致する。一式の中で一意 |
| `layer` | `set.json` の `layers` にある名前。省略は最初のレイヤー |
| `priority` | 整数。大きい方が勝つ |
| `when` | 条件 (§5.3)。`{}` は常に成り立つ |
| `transition.in_ms` | 入るときに値を移す時間。チャンネルの `in_ms` で上書きできる |
| `channels.<名>.status` | `draft` (自動で埋めた) → `tuning` (調整者が取った) → `tuned` (調整者が済ませた) → `approved` (人が確定した) |
| `channels.<名>.assignee` | `{kind: "human" | "ai", ref}`。`tuning` のあいだ持つ |
| `channels.<名>.values` | キー → JSON の値。キーの意味はチャンネルが決める (§5.5) |
| `slots[].bind` | 選ばれたアセットを、どのチャンネルのどのキーに書くか |
| `slots[].chosen_by` | `clio` / `ai` / `human`。`clio` 以外は自動で書き換えない |
| `evidence` | 切り出しが書く。調整の対象ではない |

`set.json` は、レイヤーの順、キーごとの既定値、どのシチュエーションにも付ける枠のひな形、レイヤーごとの入りの待ち (§5.4) を持つ。
書き出しは同じ内容なら常に同じバイト列にする (キーの順を固定、`ergo_scenario` と同じ数値の書き方)。差分を読めるようにするため。

### 5.3 事実と条件

事実の宣言 (`facts.json`) は、ホストが出す事実の一覧と、分析での扱いを持つ。

```json
{ "schema": "ergo-situation-facts-v1", "facts": [
  { "name": "scene.mounted.city", "type": "bool", "role": "structural", "tags": { "true": ["city", "outdoor"] } },
  { "name": "world.daytime", "type": "string", "role": "structural", "tags": { "night": ["night"], "day": ["day"] } },
  { "name": "bb.player_hp_ratio", "type": "number", "role": "continuous", "bins": [0.25], "bin_names": ["low", "ok"] },
  { "name": "bb.score", "type": "number", "role": "ignore" }
] }
```

| `role` | 分析での扱い |
|---|---|
| `structural` | 値が変わったら区間の境目 |
| `continuous` | `bins` で区切った段が変わったら境目。段の名前は `bin_names` |
| `ignore` | 条件には書けるが、境目にも候補の条件にも使わない |

条件は次の 4 つの形だけ。

```
{ "all": [条件, ...] }   { "any": [条件, ...] }   { "not": 条件 }
{ "fact": "<名前>", "op": "eq|ne|lt|le|gt|ge|in|exists", "value": <値> }
```

- 出ていない事実への比較は成り立たない (`exists` に `false` を渡したときだけ成り立つ)。
- 型の合わない比較は読み込みで断る (`facts.json` の型と突き合わせる)。
- 深さは 8、述語は 1 件の条件につき 64 個まで。超える定義は読み込みで断る。

### 5.4 選択 (どれが有効か)

- レイヤーごとに、条件が成り立つシチュエーションの中から 1 件を選ぶ。`priority` の大きい方、同じなら述語の多い方、
  それも同じなら `id` の辞書順。同じ入力なら必ず同じ結果になる。
- 入りの待ち: 条件が `enter_after_ticks` (既定 0、`set.json` でレイヤーごと) の間つづけて成り立ってから入る。
  1 tick だけ成り立つ条件でばたつかないようにする。
- どれも成り立たないレイヤーは「なし」。`base` に条件 `{}` のシチュエーションが無いと、検査が警告する。
- 固定 (pin): 調整者がレイヤーごとに 1 件を固定できる。固定中は条件を見ない。開発用の入口からだけ受ける (§6 SIT-INV-06)。

### 5.5 適用 (チャンネルと指示)

- 有効な表現 = チャンネルごとに、`set.json` の既定値の上へ、レイヤーの順にシチュエーションの `values` を重ねたもの。
- 切り替わったとき、前の有効な表現との差を **指示** の列にして出す。

```cpp
struct Directive { std::string channel, key; std::string value_json; int blend_ms; bool revert; };
struct IChannelApplier { virtual void apply(const Directive* list, std::size_t count) = 0; };
```

- `ergo_situation` はチャンネルの中身を知らない。ホストがチャンネルごとに適用役を登録する。
  適用役の無いチャンネルの指示は捨てずに数え、状態 (§5.10 のライブ) に出す。
- 標準のキー:

| チャンネル | キー | 値 | 適用 |
|---|---|---|---|
| `look` | `ergo_bind` の変数名 (`look.exposure` など) | その変数の型 | ホストの変数へ書く。付随ターゲット `ergo_situation_bind` が `ergo_bind` の変数へ書く適用役を持つ。Pictor の値へ写すのはホスト (今の lookdev と同じ) |
| `look` | `pictor.profile` | プロファイルのファイル名 | ホストが Pictor のホットリロードへ渡す (任意) |
| `sound` | `music.state` | State の名前 | `snd_set_music_state` |
| `sound` | `snapshot.<名前>` | 重み 0..1 | `snd_apply_snapshot` |
| `sound` | `param.<名前>` | 数 | `snd_set_param_global` |
| `sound` | `bus.<名前>.volume_db` | dB | `snd_set_bus_volume` |
| `sound` | `event.enter` / `event.exit` | Event の名前 | 入るとき・出るときに 1 回鳴らす (差ではなく、切り替えそのものに付く) |
| どれでも | ホストが決めたキー | 任意 | ホストの適用役 |

- 付随ターゲット `ergo_situation_sonus` (Sonus を取り込んだビルドだけ) が `sound` の標準キーを Sonus の C API に当てる。
  Sonus を取り込まないビルドでは作らない (`sonus` プラグインと同じ扱い)。
- 切り替えのたびに、出来事 `module = "situation"`、`event = "enter:<id>"` / `"exit:<id>"` をホストの出口へ出す。
  ホストがこれを `ergo_scenario` に流せば、切り替えの tick のずれが既存の再生検証で見つかる。

### 5.6 分析 (記録 → 候補)

記録 (`ergo-situation-trace-v1`) は 1 行 1 件の JSON。

```
{"schema":"ergo-situation-trace-v1","host":"<任意の名前>","unit":"tick","facts_hash":"<facts.json の hash>"}
{"t":600,"facts":{"scene.mounted.city":true,"world.daytime":"night"},"locator":{"scenario":"a.scenario.json"},"shot":"shots/000600.png"}
{"t":640,"events":[{"module":"physics","event":"landed","value":0}]}
{"t":905,"facts":{"bb.player_hp_ratio":0.2}}
```

- `facts` は変わった分だけ。`unit` は `tick` か `page` (頁送りのゲームは頁を単位にする)。
- `shot` と `locator` は付けられる行にだけ付ける。分析は、区間の中で両方を持つ行を代表に選ぶ。

分析 (`ergo_situation_analysis`、コマンド `ergo_situation analyze`) は決定的で、同じ記録と同じ一式から同じ結果を出す。

1. 事実の列を作り、`role` に従って **署名** (structural の値と continuous の段の組) を tick ごとに求める。
2. 署名が変わる所で区間に切る。`min_segment` (既定 30 単位) より短い区間は「一時的」として前後へ寄せ、数だけ報告する。
3. 同じ署名の区間を 1 つの **候補** にまとめる (同じ状況が何度も現れても候補は 1 つ)。
4. 候補の条件は、ほかの候補と区別するのに要る最小の述語の組にする (多い値から順に外す貪欲法。同数は事実の名前順)。
5. 候補ごとに、合計の長さ・現れた回数・多い出来事の上位・代表の `t` / 画面 / 戻り方を出す。
6. 既にある定義と突き合わせる。候補の署名が既存の `when` を満たせば「定義済み」、満たさなければ「未定義」。
   どの候補にも満たされない既存の定義は「未到達」。
7. **被覆率** を出す: 記録の長さのうち、`approved` / `tuned` / `draft` / 未定義 がそれぞれ占める割合を、チャンネルごとに。

結果は `ergo-situation-analysis-v1` の JSON。

名前とタグ: 既定は `facts.json` の `tags` から機械的に作る (名前は署名の値をつないだもの)。
LLM を使う設定 (`ERGO_SITUATION_BACKEND`、`vfx-suggest` と同じ形) があるときだけ、候補の署名・出来事の上位・代表の画面を渡して
名前とタグの案を受け取る。**LLM の出力は名前とタグにしか使わない**。境目・条件・被覆率は変わらない。

### 5.7 切り出し (候補 → 下書き)

`ergo_situation extract` は「未定義」の候補から下書きを作る。

- `id` は名前から作り、作れなければ `sit-<署名の hash の先頭 8 桁>`。
- `when` は分析が出した条件、`tags` は分析のタグ、`slots` は `set.json` のひな形、チャンネルは `status: "draft"` で値は空。
- 代表の画面を `evidence/<id>/` に写し、`evidence` に記録の名前・tick の範囲・戻り方を書く。
- **既にあるファイルは書き換えない**。「定義済み」の候補には、根拠 (画面と戻り方) だけを足す (4 件まで、古い順に捨てる)。

場面の呼び出しは 2 通り用意する。

| 方法 | 内容 | 要るもの |
|---|---|---|
| 固定 (pin) | そのシチュエーションを有効にする。ゲームの状態は動かさず、絵と音だけがその場面のものになる | なし (どのホストでも使える) |
| 場面へ移動 (goto) | 根拠の戻り方をホストへ渡し、ホストがその場面へ移る | ホストが `ISituationStage::go(locator_json)` を実装する。`ergo_scenario` を使うホストは、シナリオの再生で実装できる |

### 5.8 Clio の自動割り当て

付随ターゲット `ergo_situation_resource` (`ergo_resource` を使う) と、コマンド `ergo_situation assign`。

- 枠ごとに `resolve_candidates(catalog, 枠の want ∪ シチュエーションの tags, 枠の hint か名前, 5)` を呼び、候補と点を `candidates` に書く。
- いちばん上の候補の点が枠の `min_score` (既定 10 = タグが 1 つは合う) 以上なら `chosen` にし、`chosen_by: "clio"` とする。
  `bind` があれば、選ばれた項目の名前をそのキーの値に書く。
- やり直しの規則:
  - `chosen_by` が `human` / `ai` の枠は、候補の一覧だけ更新し、選択と値は変えない。
  - チャンネルが `draft` でなくなったら、そのチャンネルに `bind` する枠の値は書かない。
- 採点は `ergo_resource` のものをそのまま使う (タグ一致 +10、名前一致 +5、名前の一部 +2)。この設計で重みを変えない。
- カタログは `ergo_resource` のマニフェスト。ルックのプリセット (`.look`) と Sonus のプロジェクトの名前 (音楽 State・スナップショット・Event) を
  項目にする生成コマンド `ergo_situation catalog` を入れる。タグは、ゲームのリポに置くタグの表 (`catalog-tags.json`: 名前 → タグ) から取る。
  Curare のタグ語彙との同期は `ergo_resource` と同じく範囲の外 (§9 の 6)。

### 5.9 調整依頼

依頼の文書は別に持たない。状態はシチュエーションのチャンネル (`status`・`assignee`) が正で、依頼の文面はそこから作る。

**人間へ**: `situation` プラグインが、代表の画面・名前・タグ・Clio が埋めた内容・足りないキーを Concordia の `POST /v1/chat` で通知する
(チャンネル名はプロフィールで指定)。調整者は Studio の「シチュエーション」タブで受け取る (§5.10)。

**AI へ**: `situation` プラグインが Concordia の `POST /v1/delegation/invoke` を呼ぶ (テンプレート名はプロフィールで指定)。依頼の文面に入れるもの:
シチュエーションのファイルの場所、根拠の画面、カタログ、チャンネルのキーの一覧と範囲、Studio の経路 (値を当てる・撮影する)。
AI の成果は **提案** (`proposals/<id>.<channel>.<n>.json`、`ergo-situation-proposal-v1`: 値、枠の選択、理由、当てた後の画面) で、
シチュエーションのファイルは書き換えない。タブに差分つきで出て、人が「採用」すると値が入り `tuned` になる (§9 の 1)。

状態の移り方:

| 操作 | 前 | 後 |
|---|---|---|
| 依頼を出す / 調整者が取る | `draft`・`tuned` | `tuning` (`assignee` が入る) |
| 調整者が済ませる / 提案を採用する | `tuning` | `tuned` |
| 人が確定する | `tuned` | `approved` |
| 値を変える | `approved` | `tuned` (確定は外れる) |

### 5.10 Ergo Studio の `situation` プラグイン

`tools/studio/plugins/situation/` とタブ「シチュエーション」。`IPluginHttp` と WS を持つ。

| 経路 | 内容 |
|---|---|
| `GET /situation/api/set` | 一式の一覧 (チャンネルごとの状態、担当、被覆率の最後の結果) |
| `GET /situation/api/situations/<id>` | 1 件の全文 |
| `POST /situation/api/situations/<id>/patch` | `{channel, key, value}` か `{channel, key, remove: true}` か `{slot, chosen}`。1 キーだけ書き換える |
| `POST /situation/api/situations/<id>/status` | `{channel, status}` (§5.9 の表にある移り方だけ) |
| `POST /situation/api/situations/<id>/request` | `{channel, to: "human" | "ai"}` |
| `POST /situation/api/situations/<id>/capture` | `{channel}`。実行中のゲームの今の値を取り込む (下) |
| `POST /situation/api/analyze` / `extract` / `assign` | `{trace: "<記録フォルダの中のファイル名>"}` など。コマンドと同じ処理 |
| `GET /situation/api/proposals`、`POST .../adopt` / `reject` | AI の提案 |
| `GET /situation/api/live` | 実行中のゲームの、レイヤーごとの有効なシチュエーション・固定・事実・適用役の無い指示の数 |
| `POST /situation/api/live/pin` / `goto` | `{layer, id | null}` / `{id}` |
| WS `/situation/ws` | ゲームが `state` を送り、Studio の `patch` / `pin` / `goto` をゲームへ転送する |

- ゲーム側のクライアントは付随ターゲット `ergo_situation_link` (`ergo_common_ws` を使う。`ergo_scene_link` と同じ作り)。
  `patch` は届いた tick の境目で一式に当て、差の指示がすぐ出る。調整者は値を変えた結果をその場で見聞きする。
- 取り込み (`capture`):
  - `look`: `variable` プラグイン経由で `look.preset` を読み、下のレイヤーと既定値を重ねた結果との **差だけ** を `values` に書く。
  - `sound`: `sonus` プラグインの上書きの一覧 (バンクの値と違う値) を `bus.<名前>.volume_db` などに写す。
    音楽 State とスナップショットは、タブの中でカタログの名前から選ぶ。
- 変更系は Studio の変更ガード (`plugins/common/mutation_guard`) を通す。読み書きするフォルダはプロフィールの
  `situation` (`dir`・`catalog`・`traces`) からだけ取り、要求の本文からパスを受け取らない。
- タブの構成: 受け箱 (チャンネル別の状態と根拠の画面) / 詳細 (条件、キーごとの値、枠の候補) / 分析 (被覆率、未定義、未到達) /
  ライブ (今のシチュエーション、固定、場面へ移動)。

### 5.11 検査

`ergo_situation check <dir>` (終了コードは誤りがあれば 0 以外)。

| 検査 | 重さ |
|---|---|
| スキーマ、`id` とファイル名、レイヤー名 | 誤り |
| 条件が `facts.json` に無い事実を使う、型が合わない | 誤り |
| チャンネルのキーがキーの一覧に無い、値が範囲の外 (一覧は `look.*` の変数の書き出しと Sonus のプロジェクトから作る `keys.json`) | 誤り |
| 枠の `chosen` がカタログに無い | 誤り |
| `base` に条件 `{}` のシチュエーションが無い | 警告 |
| 同じレイヤー・同じ `priority` で、同時に成り立ちうる 2 件 (互いに排他と示せないもの) | 警告 |
| `approved` でないチャンネルの数 | 報告 (`--require-approved` で誤りにする) |
| `--trace` を渡したとき: 被覆率、未到達 | 報告 |

読み直し: `SituationSet::reload_changed()` を開発用ビルドのホストが呼ぶ。壊れたファイルはその 1 件だけ前の版を保ち、理由を状態に出す
(`ergo_hot_reload` の「合わないモジュールは採らず旧モジュールを維持」と同じ考え方)。

### 5.12 Sonus・Pictor・Clio を変更しない根拠

| 相手 | 使う入口 | 変更が要らない理由 |
|---|---|---|
| Sonus | 公開 C API の `snd_set_music_state`・`snd_apply_snapshot`・`snd_set_param_global`・`snd_set_bus_volume`、ツールの核 (上書きの一覧)、プロジェクトの JSON (名前の一覧) | 実行時に State・スナップショット・パラメータ・バス音量を変える入口が既にある。契約 (凍結中) に足すものは無い |
| Pictor | プロファイル JSON とそのホットリロード、ポストプロセスのパラメータ | 絵の値はホストの変数を通る。Pictor は Ergo にもシチュエーションにも依存しない |
| Clio (LUDIARS/Clio) | 使わない。採点は `ergo_resource` | `ergo_resource` が Clio と同じ重みの C++ 実装で、ネットワークに出ない |

## 6. 不変条件

| ID | 内容 |
|---|---|
| SIT-INV-01 | 選択は決定的。同じ事実の列と同じ一式から、同じ tick に同じシチュエーションが有効になる |
| SIT-INV-02 | `ergo_situation` は描画・音・ネットワーク・ほかの `ergo_*` モジュール (`ergo_common` を除く) に依存しない。つなぎは付随ターゲットに置く |
| SIT-INV-03 | 分析・切り出し・割り当ては、既にあるシチュエーションの `when`・`values`・人や AI の選択を書き換えない |
| SIT-INV-04 | LLM の出力は名前とタグの案にだけ使う。LLM が無くても全部の段が動く |
| SIT-INV-05 | AI の提案はシチュエーションのファイルを書き換えない。値が入るのは採用の操作だけ |
| SIT-INV-06 | 固定・場面へ移動・値の書き換えを受けるのは `ergo_situation_link` を入れたビルドだけ。配るビルドには入れない |
| SIT-INV-07 | Studio が読み書きするフォルダはプロフィールからだけ取る。要求の本文のパスを使わない |
| SIT-INV-08 | 書き出しは同じ内容なら同じバイト列。保存はチャンネル・キー単位で、ほかのチャンネルの値を変えない |
| SIT-INV-09 | Sonus も Pictor も無いビルドで、定義の読み込み・選択・分析・検査とそのテストが動く |

## 7. 実装の分割と受入条件

最小版を先に作る分け方はしない。設計した機能を 6 本に分け、どれも配線とテストまで含める。

| # | 範囲 | 受入条件 |
|---|---|---|
| S1 | `ergo_situation` (型、JSON の読み書き、条件、選択、指示、一式の読み込みと読み直し、記録の書き手、検査の中身)、`spec/module/situation.md`、`module_list.md` / `.yaml`、ドメインの membership | 条件の全演算子と境界、選択の順位と入りの待ち、レイヤーの重ね合わせと差の指示、壊れたファイルの扱い、書き出しのバイト一致、深さと個数の上限。SIT-INV-01・02・08 のテスト |
| S2 | `ergo_situation_analysis` と CLI `ergo_situation` (`analyze` / `extract` / `assign` / `catalog` / `check`)、`ergo_situation_resource` | 記録済みの記録ファイルから、区間・候補・最小の条件・被覆率・未到達が期待どおり出る (結果のファイルとバイト一致)。切り出しが既存を書き換えない。割り当てのやり直しの規則。SIT-INV-03 のテスト |
| S3 | 付随ターゲット: `_scene`・`_cast`・`_blackboard` (事実の出どころ)、`_scenario` (出来事の出入り、戻り方)、`_bind` (絵の適用役)、`_sonus` (音の適用役、Sonus を取り込んだビルドだけ)、`_link` | 各出どころが決まった名前の事実を出す。`_sonus` は Sonus の手で進めるデバイスで、State・スナップショット・パラメータ・バス音量が出力に効くことを確かめる (`sonus` プラグインのテストと同じ手法)。`_link` は Studio の WS と往復する |
| S4 | Studio の `situation` プラグイン (経路、保存、ライブの中継、取り込み) とタブ、`spec/feature/tool/situation.md`、プラグイン一覧 | 経路ごとの成功と失敗 (400 / 404 / 409、変更ガードの 403)。1 キーの書き換えがほかのチャンネルを変えない。取り込みが差だけを書く。SIT-INV-06・07 のテスト。タブの操作のテスト |
| S5 | 調整依頼: 人間への通知、AI への委託、提案の一覧・採用・却下、LLM の名前付け | Concordia を差し替えたテストで、通知の本文・委託の本文・提案の採用で値と状態が変わること。LLM の設定が無いときの動き。SIT-INV-04・05 のテスト |
| S6 | 使用例 `examples/situation_demo` (窓なし。場面が 3 つ以上切り替わり、レイヤーが 2 つある) と、通しの ctest | 記録 → 分析 → 切り出し → 割り当て → 検査 → 実行時の切り替えが 1 本のテストで通る。切り替えの出来事が `ergo_scenario` の再生検証に載り、条件を 1 tick ずらすと落ちる。SIT-INV-09 |

検証ホストへの適用は、S1〜S4 が main に入ってからホストのリポで行う (§8)。

## 8. 検証ホストへの適用 (概要)

検証ホストは Ergo を取り込んでいる非公開のノベル ADV。固有の設計はそのリポに置く。本リポに書くのは、この設計が満たすべき条件だけ。

- 単位は tick ではなく頁。記録の `unit: "page"` を使う。
- Ergo のシーン文書・`ergo_cast`・`ergo_blackboard` を使っていない。事実はホストが自分で出す (§4.3 を採った理由)。
- 絵は Pictor ではなくホスト自前の描画で、Pictor は文字の描画にだけ使っている。**このホストでは `look` のうち Pictor へ写す経路は確かめられない。**
  Pictor の経路は S6 の使用例か、Pictor で描くホストで確かめる (§9 の 7)。
- 音は Sonus を直接使っている。`sound` の標準キーに加えて、ホストが持つ「場面ごとの部屋の響き」をホストのキーとして載せる。
- 配るビルドには Studio も `ergo_bind` も入らない。`ergo_situation` (依存は `ergo_common` だけ) は配るビルドにも入れられる。
- 通しで遊ぶ開発用の仕組み (頁ごとに画面を書き出すオートプレイ) が既にあるので、記録の書き手はそこに付ける。

## 9. 未決事項 (推奨つき)

| # | 論点 | 推奨 |
|---|---|---|
| 1 | AI の提案を誰が採用するか | **人が採用する**。AI は `tuned` までで、`approved` は人だけ。慣れたら「AI の提案を自動で `tuned` にする」設定を足す |
| 2 | レイヤーを入れるか | **入れる**。場所 × 戦闘 × 体力のような組み合わせを 1 件ずつ定義しなくて済む。標準は `base` と `overlay` の 2 つ |
| 3 | 下書き (`draft`) の値をゲームに当てるか | **当てる**。何も出ないより、Clio が選んだ仮の音と絵が出る方が調整が速い。配る前は `check --require-approved` で止める |
| 4 | Anatomia のドメイン | **新設 `situation`** (`situation` と付随ターゲット、`tools/` の CLI)。`scene-composition` に入れると、音と分析まで抱えて範囲がぼやける |
| 5 | 通知のチャンネルと委託のテンプレート | プロフィールで指定する形にし、既定は置かない (未設定なら依頼のボタンを無効にして理由を出す) |
| 6 | Curare のタグ語彙との同期 | 今回は範囲の外。タグの表はゲームのリポに置く。同期は `ergo_resource` の「非対象」と一緒に別件で扱う |
| 7 | Pictor の経路をどこで確かめるか | S6 の使用例に、Pictor を取り込んだ構成だけで動く確認 (プロファイルの切り替え) を足す。実機の絵は Pictor で描くホストが出てから |
| 8 | 記録の単位が頁のとき、`enter_after_ticks` と `min_segment` の既定 | 単位ごとに既定を分ける (`tick`: 30、`page`: 1) |
