# シチュエーションの管理ツールと、状況を素早く再現する仕組み (実装の設計)

- 作成: 2026-12-23
- 上位の設計: [`2026-12-23-situation-workflow.md`](2026-12-23-situation-workflow.md) (統合設計)。この文書はそのうち S1 の全部、S4 と S5 の一部を実装できる細かさで決め、統合設計に無かった「再現」を足す。
- タスク: [`../tasks/2026-12-23-situation-tool.md`](../tasks/2026-12-23-situation-tool.md)
- 例に出す場面 (夜の港) は架空のもの。

## 1. 作るもの

| # | 名前 | 何か | PR |
|---|---|---|---|
| 1 | `ergo_situation` | シチュエーションの型・条件・選択・重ね合わせ・遷移・読み込み・書き出し・検査。依存は `ergo_common` だけ | A |
| 2 | `ergo_situation_stage` | 再現レシピ、差分の手順を作る純関数、手順を当てる役、解析済みシーンと読み込み済みアセットの使い回し、今の状態の保存 | A |
| 3 | `ergo_situation_link` | 動いているゲームと Studio をつなぐ口 (`/situation/ws`) | A |
| 4 | `examples/situation_stage` | 画面を持たない通しの例。定義・シーン・対応表を読み、Studio からの要求で再現して結果を出す | A |
| 5 | Studio の `situation` プラグインとタブ | 定義の一覧・編集・検査・保存、再現レシピの一覧と実行、動いているゲームの状態の表示と試し | B |

PR A がマージされてから PR B を出す。B はライブラリ 1〜3 を使う。

今回入れないもの (統合設計の後続): 記録と VLM の観察と区切り (S2)、Clio の解決と作成の依頼 (S3)、絵と音の適用役の標準実装 (S4 の残り)、提案と採用と確定の流れ (S5 の残り)。タブには「未対応」と出さず、項目そのものを置かない。

## 2. 用語

| 語 | 意味 |
|---|---|
| 事実 | ゲームが毎 tick 出す、名前付きの値 (真偽・数・文字)。例 `area.name = "harbor"` |
| シチュエーション | 条件 (`when`) が成り立つ間だけ有効になり、キーの値と要求するアセットを持つ定義 |
| レイヤー | 同時に 1 件だけ有効になる軸。上のレイヤーが書いたキーが下のレイヤーの値に勝つ |
| キー | 絵や音の調整値 1 つ。例 `look.exposure`、`sound.bus.ambience.gain` |
| 指示 | 今の tick で当てるべきキーと値の一覧 (`Directive`)。ホストがこれを絵と音へ当てる |
| 再現 | そのシチュエーションが成り立つ状態へ、遊び進めずに持っていくこと |
| 再現レシピ | 再現に要るもの (シーン、キャストの有効・無効、変数、事実、カメラ、先に読むアセット) を書いたファイル |

## 3. ファイル

シチュエーションのフォルダ 1 つに次を置く。場所はホストが決める (Studio にはプロフィールの `situation.dir` で渡す)。

```
<situation dir>/
  set.json                    レイヤーと既定の待ち
  keys.json                   キーの一覧
  facts.json                  事実の一覧 (名前・型・説明・出どころ)
  situations/<id>.situation.json
  stages/<id>.stage.json      再現レシピ
  assets.lock.json            抽象アセット → 実物 の対応表
  work/<id>.json              開発用 (状態・担当・根拠)。配る用の書き出しに入れない
```

`id` は `[a-z0-9][a-z0-9-]{0,63}`。再現レシピの `id` だけ `/` を 1 つ含められる (`<situation id>/<名前>`、ファイル名では `/` を `__` にする)。

### 3.1 `set.json`

```json
{
  "schema": "ergo-situation-set-v1",
  "unit": "tick",
  "layers": [
    {"id": "place",   "title": "場所"},
    {"id": "weather", "title": "天気"},
    {"id": "event",   "title": "出来事"}
  ],
  "enter_hold": 0, "exit_hold": 1,
  "transition": {"in_ms": 400, "out_ms": 400}
}
```

- `layers` は先頭が最下層。1〜16 件。
- `unit` は待ちを数える単位。`tick` (既定) か `page` (ホストが `Runtime::advance_unit()` を呼んだ回数)。
- 待ちと遷移の既定値。シチュエーションごとに上書きできる。

### 3.2 `keys.json`

```json
{
  "schema": "ergo-situation-keys-v1",
  "keys": [
    {"key": "look.exposure", "channel": "look", "type": "number", "min": -4, "max": 4,
     "default": 0, "blend": "linear", "apply": "frame", "title": "露出"},
    {"key": "look.lut", "channel": "look", "type": "string", "default": "",
     "blend": "step", "apply": "swap", "title": "LUT"},
    {"key": "sound.bus.ambience.gain_db", "channel": "sound", "type": "number", "min": -60, "max": 6,
     "default": 0, "blend": "linear", "apply": "frame", "title": "環境音の音量 (dB)"}
  ]
}
```

- `type`: `number` / `bool` / `string`。`number` だけ `min`・`max` を持てる (範囲の外は検査で誤り、実行時は丸める)。
- `blend`: `linear` (数だけ) / `step` (遷移の始まりで切り替える)。`bool` と `string` は `step` だけ。
- `apply`: `frame` (毎 tick 当ててよい) / `swap` (切り替えに待ちが要る) / `rebuild` (作り直しが要る)。コアは値を変えず、指示に載せてホストへ知らせるだけ。
- キーの名前は `[a-z0-9_.]{1,96}`、最大 512 件。

### 3.3 `facts.json`

```json
{
  "schema": "ergo-situation-facts-v1",
  "facts": [
    {"fact": "area.name",  "type": "string", "title": "今いる区域", "source": "host"},
    {"fact": "clock.hour", "type": "number", "title": "ゲーム内の時刻", "source": "blackboard", "ref": "clock.hour"}
  ]
}
```

`source` は説明用 (`host` / `scene` / `cast` / `blackboard` / `marker`)。コアは事実がどこから来たかを見ない。検査は「条件が使う事実がここに載っているか」「型が合うか」を見る。

### 3.4 `<id>.situation.json`

統合設計 3.4 の形のまま。今回コアが読む項目:

```json
{
  "schema": "ergo-situation-v1",
  "id": "harbor-night",
  "title": "夜の港",
  "layer": "place", "priority": 10,
  "describe": {"summary": "夜の港。人は 1 人、静か", "tags": ["outdoor", "harbor", "night"]},
  "when": {"all": [
    {"fact": "area.name",  "op": "eq", "value": "harbor"},
    {"any": [{"fact": "clock.hour", "op": "ge", "value": 19}, {"fact": "clock.hour", "op": "lt", "value": 5}]}
  ]},
  "enter": {"hold": 0}, "exit": {"hold": 1},
  "transition": {"in_ms": 800, "out_ms": 600},
  "needs": [{"id": "amb", "asset": "asset:harbor-night/ambience", "kind": "sound.ambience"}],
  "channels": {
    "look":  {"values": {"look.exposure": -0.6, "look.lut": "night_teal"}},
    "sound": {"values": {"sound.bus.ambience.gain_db": -3}}
  }
}
```

- `describe` はコアが中身を解釈しない (そのまま持ち、書き戻すときも保つ)。知らない項目も同じく保つ。
- 条件の節: `{"all":[…]}` / `{"any":[…]}` / `{"not":…}` / `{"fact","op","value"}`。`op` は `eq ne lt le gt ge in exists`。`in` の `value` は配列、または `{"from":a,"to":b}` (a 以上 b 未満)。入れ子は 8 段まで、節は 1 件あたり 64 個まで。
- `when` が無い定義は、事実では有効にならない (ピン留めと再現のときだけ有効になる)。

### 3.5 `<id>.stage.json` (再現レシピ)

```json
{
  "schema": "ergo-situation-stage-v1",
  "id": "harbor-night/pier",
  "situation": "harbor-night",
  "title": "夜の港、桟橋の端",
  "scenes": [{"file": "scenes/harbor.scene.json"}, {"file": "scenes/harbor_night_props.scene.json"}],
  "cast": [{"scene": "harbor", "active": true, "actors": {"lamp_01": true, "crowd": false}}],
  "blackboard": {"clock.hour": 23},
  "facts": {"area.name": "harbor"},
  "camera": {"scene": "harbor", "pos": [4, 1.6, -12], "target": [0, 1.2, 0], "fov_deg": 40},
  "assets": ["asset:harbor-night/ambience"],
  "locator": {"chapter": "c2", "point": "pier"},
  "pin": true
}
```

- どの項目も省ける。全部省いたレシピは「ピン留めだけ」になる。
- `scenes[].file` はシーンの置き場 (ホストが渡すルート) からの相対パス。`..`・絶対パス・ドライブ名は読み込みで誤りにする。
- `cast` の `scene` と `actors` の鍵は `ergo_cast` のシーンの名前とアクターの名前。
- `blackboard` はホストの変数へ書く値、`facts` は事実の上書き (ホストが出す値より優先。再現を解くまで続く)。
- `camera` は `scene` のカメラ (`ergo_scene` の `Camera`) を置き換える。
- `assets` は先に読む抽象アセット。省くと、`situation` の `needs` を全部読む。
- `locator` はホストだけが意味を知る戻り先。コアは JSON のままホストへ渡す。
- `pin` が真 (既定) なら、再現のあとそのシチュエーションをレイヤーにピン留めする。

### 3.6 `assets.lock.json` (対応表)

```json
{
  "schema": "ergo-situation-assets-lock-v1",
  "entries": [
    {"asset": "asset:harbor-night/ambience", "kind": "sound.ambience", "state": "resolved",
     "file": "audio/harbor_loop.ogg", "tags": ["harbor", "night"], "by": "human"},
    {"asset": "asset:harbor-night/music", "kind": "sound.music", "state": "resolved",
     "name": "state:harbor_calm", "by": "human"},
    {"asset": "asset:harbor-night/look", "kind": "look.preset", "state": "missing"}
  ]
}
```

- `state`: `resolved` / `ambiguous` / `missing` (統合設計 4.4)。`by`: `auto` / `human` / `ai`。
- 実物は `file` (アセットの置き場からの相対パス) か `name` (ファイルでない実物。音楽の State の名前など) のどちらか。
- 先読みの対象は `resolved` で `file` を持つものだけ。`name` の実物は指示に載せてホストへ渡す。
- 今回この表を書くのは人 (Studio のタブ) だけ。Clio が書くようになっても形は変えない。

### 3.7 配る用の書き出し

`export_set()` が 1 つの JSON (`ergo-situation-pack-v1`) にまとめる。入れるのは `set`・`keys`・定義の `id/layer/priority/when/enter/exit/transition/needs/channels` と、対応表のうち `resolved` の行の `asset/kind/file/name`。`describe`・`title`・`facts.json`・`work/`・`stages/` は入れない。ゲームは `load_pack_from_memory()` で読む (束や暗号化はホストの仕事)。

## 4. `ergo_situation` (コア)

ヘッダは `include/ergo/situation/`、ソースは `src/situation/`、名前空間は `ergo::situation`。CMake のオプションは `ERGO_BUILD_SITUATION`。

| ヘッダ | 中身 |
|---|---|
| `value.h` | `Value` (真偽・数 (`double`)・文字)、比較 |
| `facts.h` | `Facts`: `set` / `clear` / `get`、上書き `set_override` / `clear_override` / `clear_overrides` |
| `condition.h` | 条件の木、`Tri { False, True, Unknown }`、`evaluate(cond, facts, missing*)` |
| `definition.h` | `LayerDef`・`KeyDef`・`FactDef`・`Definition`・`Need`・`Set` |
| `stage_recipe.h` | `StageRecipe`・`CameraSpec` と読み書き、置き場の中に収まる相対パスかの判定。型と JSON だけで、手順を作る・当てるのは `ergo_situation_stage` (実装で足した。`Set` がレシピの一覧を持ち、`check_set` の `SIT-C08` がレシピを見るので、型はコアに要る) |
| `finding.h` | `Finding`・`Severity` (実装で分けた。`check.h`・`lock.h`・`load.h` が共通で使うため) |
| `load.h` | `load_set_from_dir(path)`、`load_set_from_memory(files)`、`load_pack_from_memory(text)`、`export_set(set, lock)`、`to_json(Definition)`、`parse_definition`、`set_hash` |
| `check.h` | `check_set(set, lock*)` → `Finding{severity, code, situation, path, message}` の列。`seal_set(set, lock*)` はコードで組んだ `Set` を検査して使える状態にする |
| `runtime.h` | `Runtime`・`Directive`・`Event`・`Snapshot` |
| `lock.h` | 対応表の型と読み書き |

### 4.1 条件 (三値)

- 事実が無い、または型が条件と合わないとき、その節は `Unknown`。足りなかった事実の名前を `missing` に足す。
- `all`: 1 つでも `False` なら `False`、残りに `Unknown` があれば `Unknown`、全部 `True` で `True`。`any` はその逆。`not` は `Unknown` を保つ。
- `exists` だけは事実の有無を真偽で返す (`Unknown` にならない)。
- 文字と数の比較は `Unknown` (黙って変換しない)。数は `double` で比べ、`eq` は完全一致。

### 4.2 選択 (レイヤーごと)

各 tick、レイヤーごとに次を行う。

1. そのレイヤーの定義を `priority` の大きい順、同じなら `id` の小さい順に見て、条件が `True` の最初の 1 件を「候補」にする。`Unknown` は `True` として扱わない。
2. 今有効な定義の条件が `True` のままなら、候補の `priority` が今より大きいときだけ切り替えに向かう。同じか小さいなら今のまま (ばたつきを防ぐ)。
3. 今有効な定義の条件が `False` か `Unknown` になったら、出の待ちを数える。待ちは `exit.hold` 単位ぶん続いたときに終わる。途中で `True` に戻れば数え直す。
4. 候補が、入りの待ち (`enter.hold` 単位ぶん続けて候補) を終えたら切り替える。今のが出の待ちを終えていて候補が無ければ、そのレイヤーは空になる。
5. ピン留めされたレイヤーは 1〜4 を行わず、ピン留めした定義を有効にする。

切り替えのたびに `Event{kind: Enter | Exit, layer, id, tick}` を出す。

### 4.3 重ね合わせと遷移

- キー 1 つの目標値は、そのキーを書いている定義のうち、いちばん上のレイヤーで有効なものの値。どのレイヤーも書いていなければ `keys.json` の既定値。
- レイヤーの切り替えは、入る側の `in_ms`、空になるときは出る側の `out_ms` をかけて行う。`linear` のキーは前の出力値から目標値へ直線で動かす。`step` のキーは遷移の始まりで目標値にする。
- 遷移の途中で目標が変わったら、そのときの出力値から新しい目標へ向かい直す (時間は新しい遷移のもの)。
- 試し (`preview`) の値は重ね合わせの結果より優先する。解除するとその tick から重ね合わせの値に戻る (遷移なし)。重ね合わせは試しの間も進める。切り替わった tick の出力は元の値のままで、次の tick から `dt_ms` ぶん進む。最初の tick は遷移をせず目標値にし、全部のキーの `changed` を真にする (ホストが最初の状態を当てられるようにする)。
- `Directive` は `{key, value, apply, changed}` の列と、有効な定義の `needs` を対応表で引いた `{need id, asset, kind, file | name, state}` の列。`changed` は前の tick の出力と違うときに真。

### 4.4 `Runtime`

```cpp
class Runtime {
public:
    explicit Runtime(std::shared_ptr<const Set> set, std::shared_ptr<const AssetLock> lock = {});
    void tick(const Facts& facts, double dt_ms);     // 選択・遷移・指示の更新。1 tick に 1 回
    void advance_unit();                             // unit が page のとき、ホストが頁送りで呼ぶ
    const Directive& directive() const;
    std::vector<Event> drain_events();
    Snapshot snapshot(const Facts* facts = nullptr) const;   // レイヤーごとの有効・候補・待ち、定義ごとの三値。facts を渡すと足りない事実も出す
    bool swap_set(std::shared_ptr<const Set>, std::shared_ptr<const AssetLock>);  // 有効な id は保つ。無くなった id のレイヤーは空にする。使えない Set は断って false
    void set_lock(std::shared_ptr<const AssetLock>);         // 対応表だけを差し替える
    const Set* set() const;  const AssetLock* lock() const;  uint64_t tick_count() const;
    // 開発用。ERGO_SITUATION_DEV が無いビルドでは何もしない
    bool pin(const std::string& layer, const std::string& id);
    void unpin(const std::string& layer);
    void unpin_all();
    bool preview(const std::string& key, const Value& v);
    void preview_clear();
};
```

- スレッドは 1 つ (ゲームの tick のスレッド) から呼ぶ。内部にロックを持たない。
- 実装で変えたところ: `snapshot` は事実を引数で受け取る (`Runtime` は事実を覚えないので、足りない事実を出すにはその場で評価し直す必要がある。渡さなければ直前の tick の三値だけを返す)。`swap_set` は結果を返す (誤りのある `Set` を断ったことを呼び手が知るため)。`set`・`lock`・`set_lock`・`tick_count` は、再現の役とつなぎが `Runtime` の持つ定義と対応表を読むために足した。
- `tick` はメモリを確保しない作りにする (指示と状態は作るときに大きさを決める)。定義 256 件・キー 512 件・レイヤー 16 を上限にし、読み込みで超えたら誤り。
- `ERGO_SITUATION_DEV` は、`ERGO_BUILD_SITUATION_LINK` が ON のとき `ergo_situation` に PUBLIC で付く定義。配るビルドはこれを OFF にして、ピン留め・試し・事実の上書きが効かない形にする (`Facts::set_override` も何もしない)。

### 4.5 検査 (`check_set`)

| 符号 | 重さ | 何を見るか |
|---|---|---|
| `SIT-C01` | 誤り | `id` の重複、形に合わない `id`、知らないレイヤー |
| `SIT-C02` | 誤り | 知らないキー、型違い、範囲の外、`bool`/`string` に `linear` |
| `SIT-C03` | 誤り | 条件の形 (知らない `op`、深すぎる入れ子、`in` の値の形) |
| `SIT-C04` | 警告 | 条件が使う事実が `facts.json` に無い、または型が合わない |
| `SIT-C05` | 警告 | 同じレイヤー・同じ `priority` の定義が 2 件以上 (実行時は `id` の順) |
| `SIT-C06` | 警告 | `needs` の抽象アセットが対応表に無い、または `resolved` でない |
| `SIT-C07` | 警告 | `when` が無い定義 (ピン留めと再現でしか有効にならない) |
| `SIT-C08` | 誤り | 再現レシピが知らないシチュエーションを指す、パスが置き場の外を指す |
| `SIT-C09` | 誤り | 上限 (定義・キー・レイヤー・節) を超えた、JSON が壊れている、`schema` が違う |

読み込みは誤りがあっても止めず、読めた分と所見の両方を返す (ツールが壊れたファイルを直せるようにする)。`Runtime` に渡せるのは誤りが 0 件の `Set` だけ (`Set::usable()`)。`usable()` は `Set::sealed_ok` を返す。これを真にするのは読み込みの口 (読み取りの所見と `check_set` の所見の両方に誤りが無いとき) と `seal_set` だけ (実装で決めた。`usable()` のたびに検査を走らせない)。

## 5. 再現 (`ergo_situation_stage`)

### 5.1 3 つの段

| 段 | 何をするか | かかる時間の目安 | 向く使い方 |
|---|---|---|---|
| ピン留め | レイヤーにその定義を固定する。世界はそのまま | 次の tick | 絵と音の値だけを確かめる |
| 再現 | レシピのとおりにシーン・キャスト・変数・事実・カメラをそろえ、アセットを先に読み、ピン留めする | 2 回目からはファイルを読まない | その場面で見聞きして調整する |
| 戻り先 | `locator` をホストへ渡し、ホストが自分の方法でその場所へ行く | ホスト次第 | シーンで組み立てられない進行 (台本の頁など) |

レシピが `locator` を持ち、ホストが戻り先に対応していれば、戻り先 → 再現の順に行う。

### 5.2 速くする工夫

1. **差分だけ当てる**: 今そろっているものと同じ項目は手順にしない。前のレシピと共通のシーンは外さず残す。
2. **解析の使い回し**: 読んで解析したシーンの文書を、ファイルのパス・大きさ・更新時刻・中身のハッシュで覚える。同じなら読み直さず、覚えた文書の写しをマウントする。
3. **読み込みの使い回し**: 読んだアセットの中身を抽象アセットの名前で覚える。上限 (既定 256 MiB) を超えたら、長く使っていないものから捨てる。今のレシピが使うものは捨てない。
4. **一度に切り替える**: 準備 (読む・解析する) を先に済ませ、当てるのは tick の境目で 1 回にまとめる。組み立て途中の世界を 1 tick も見せない。
5. **測る**: かかった時間と、読んだ数・使い回した数を毎回返す。速くなったかを数字で比べられる。

### 5.3 型

```cpp
struct StageRecipe { /* 3.5 の中身 */ };

struct StageState {                       // 再現の役が今そろえているもの
    std::vector<MountedScene> scenes;     // {file, scene_id, content_hash}。自分がマウントした分だけ
    std::map<std::string, CastState> cast;
    std::map<std::string, Value> blackboard;
    std::map<std::string, Value> facts;
    std::optional<CameraSpec> camera;
    std::vector<std::string> assets;
    std::string pinned_layer, pinned_id;
    std::string locator_json;             // ホストが最後に行った戻り先 (同じなら Goto を省く)
    StageOriginals original;              // 再現が初めて書き換える前の値 {cast, blackboard, cameras}
};

struct StageStep { StageOp op; /* UnmountScene, MountScene, SetCastScene, SetCastActor, SetBlackboard,
                                  SetFact, ClearFact, SetCamera, Preload, Release, Goto, Pin, Unpin */ … };
struct StagePlan { std::vector<StageStep> prepare; std::vector<StageStep> apply; std::size_t skipped = 0; };

StagePlan plan_stage(const StageState& now, const StageRecipe& target, const Definition* situation);  // 純関数
StagePlan plan_clear(const StageState& now);                                                          // 純関数
```

- `plan_stage` は副作用を持たない。同じ入力なら同じ手順を同じ順で返す。
- 実装で足したところ: `StageState` に `original` と `locator_json` を持たせた。`plan_clear(now)` が引数だけから「元の値へ戻す手順」を全部作れるようにするため (元の値を `StageDirector` の中だけに持つと、`plan_clear` が純関数にならない)。
- 前のレシピが書いたキャスト・変数・カメラは、次のレシピが触れなければそのまま残り、解くときに元の値へ戻す。次のレシピに無い事実の上書きだけは外す (残すと条件の評価が前の場面のままになる)。マウント済みのシーンは、ファイルの中身が変わっても解くまで読み直さない。
- 手順の順: `prepare` = `Preload` と、マウントするシーンの解析。`apply` = `Goto` → `UnmountScene` (レシピに無い自分のシーン) → `MountScene` (レシピの順) → `SetCastScene` → `SetCastActor` → `SetBlackboard` → `ClearFact` → `SetFact` → `SetCamera` → `Release` → `Unpin` → `Pin`。`plan_clear` は `Unpin` → `ClearFact` → `SetCamera` / `SetBlackboard` / `SetCastActor` / `SetCastScene` (元の値) → `UnmountScene` (新しい順) → `Release`。
- 外すのは自分がマウントしたシーンだけ。ホストが自分でマウントしたシーンには触れない。

### 5.4 ホストとの口

再現の役が世界へ触る口は、役割ごとに薄く分ける。ホストは要るものだけを実装して渡す。渡さなかった口の手順は「対応しない」になり、レシピがその項目を持っていれば、その手順は失敗として報告に残る (ほかの手順は当てる)。

```cpp
struct ISceneStage {       // シーンのマウントと取り外し
    virtual ~ISceneStage() = default;
    virtual bool mount_scene(std::unique_ptr<ergo::scene::Scene> scene, std::string& err) = 0;
    virtual bool unmount_scene(const std::string& scene_id, std::string& err) = 0;
};
struct ICastStage {        // キャストの有効・無効
    virtual ~ICastStage() = default;
    virtual std::vector<std::string> cast_scenes() const = 0;   // 登録されたキャストの名前 (capture が使う。実装で足した)
    virtual bool read_cast(const std::string& scene, CastState& out) const = 0;
    virtual bool set_cast_scene(const std::string& scene, bool active, std::string& err) = 0;
    virtual bool set_cast_actor(const std::string& scene, const std::string& actor, bool active, std::string& err) = 0;
};
struct IBlackboardStage {  // 変数
    virtual ~IBlackboardStage() = default;
    virtual bool read_value(const std::string& key, Value& out) const = 0;
    virtual bool write_value(const std::string& key, const Value& v, std::string& err) = 0;
};
struct ICameraStage {      // カメラ
    virtual ~ICameraStage() = default;
    virtual bool read_camera(const std::string& scene, CameraSpec& out) const = 0;
    virtual bool write_camera(const std::string& scene, const CameraSpec& cam, std::string& err) = 0;
};
struct IGotoStage {        // 戻り先
    virtual ~IGotoStage() = default;
    virtual bool go_to(const std::string& locator_json, std::string& err) = 0;
};
struct IAssetStage {       // 読んだアセットから実体を作る・捨てる
    virtual ~IAssetStage() = default;
    virtual void on_asset_ready(const std::string& asset, const ergo::resource::LoadedResource& res) = 0;
    virtual void on_asset_released(const std::string& asset) = 0;
};
struct StageHosts {        // どれも無くてよい (所有しない)
    ISceneStage* scenes = nullptr;  ICastStage* cast = nullptr;  IBlackboardStage* blackboard = nullptr;
    ICameraStage* camera = nullptr; IGotoStage* go_to = nullptr; IAssetStage* assets = nullptr;
};
```

Ergo の部品だけで作った標準の実装を、同じターゲットに置く (ヘッダ `stage_standard.h`)。

| 標準の実装 | 受け取るもの | 使い道 |
|---|---|---|
| `SceneGraphStage` (`ISceneStage`・`ICameraStage`) | `ergo::scene::SceneGraph*` | シーンのマウントと取り外し、カメラ |
| `CastStage` (`ICastStage`) | `ergo::cast::Scene*` の一覧 (`add`) | キャストの有効・無効。`ergo_cast` のシーンは 1 つに決まっていないので、ホストが見せたいものを登録する |
| `BlackboardStage` (`IBlackboardStage`) | `ergo::blackboard::Engine*` | `ergo_blackboard` は型が完全一致でないと読めないので、対応する型を `bool`・`int32_t`・`int64_t`・`float`・`double`・`std::string` の 6 つに決める。登録されていない鍵・この 6 つ以外の型・数が型に収まらない値は失敗として返す (黙って落とさない) |

戻り先とアセットの口は、ホストごとに中身が違うので標準の実装を持たない (例がそれぞれ小さな実装を持つ)。

`ergo_scene` の `SceneGraph` に `for_each_scene(visitor)` を足す (マウント中のシーンを順に見る口が無く、空のシーンを見落とすため)。

### 5.5 再現の役 (`StageDirector`)

```cpp
class StageDirector {
public:
    StageDirector(Runtime& runtime, Facts& facts, StageHosts hosts, StageRoots roots, StageOptions opt = {});
    void set_lock(std::shared_ptr<const AssetLock> lock);
    bool request(const StageRecipe& recipe, std::string& err);   // 準備を始める。前の要求が準備中なら捨てて置き換える
    void request_clear();                                        // 再現を解く
    void tick_boundary();                                        // tick の境目で呼ぶ。準備を進め、済んでいれば当てる
    StagePhase phase() const;                                    // Idle / Preparing / Ready / Applied / Failed
    const StageReport& last_report() const;
    StageRecipe capture(const std::string& id, const std::string& situation) const;
    const StageState& state() const;
    uint64_t report_serial() const;      // 終わった回 (再現・解く) の数。つなぎが新しい報告に気づくために足した
    bool supports_goto() const;          // 戻り先の口があるか。つなぎの `hello.caps` のために足した
};
```

- `StageRoots` はシーンの置き場とアセットの置き場 (どちらもフォルダ 1 つ)。レシピと対応表のパスはこの下だけを読む。正規化したあと置き場の外へ出るパス、リンクで外を指すパスは誤りにする。1 ファイルの上限は 64 MiB (シーンは 8 MiB)。
- `StageOptions`: `cache_bytes` (既定 256 MiB)、`prepare_budget_ms` (既定 0 = 準備を 1 回の境目で終える。正の値なら、その時間を超えたら次の境目へ続きを回す)。
- 準備は呼んだスレッドで行う (今回は別スレッドを使わない)。
- 当てる途中で手順が失敗したら、残りを当てずに止め、`Failed` と失敗した手順・理由を報告に残す。途中まで当てた分は `StageState` に正しく記録する (次の要求が正しい差分を作れるようにする)。
- 初めてキャスト・変数・カメラを書き換える前に、元の値を 1 回だけ覚える。`request_clear` は、覚えた値へ戻し、自分がマウントしたシーンを外し、事実の上書きとピン留めを解き、アセットを解放する。
- `capture` は、渡された口から読める範囲で、自分がマウントしたシーン、登録されたキャストの今の有効・無効、`facts.json` で出どころが `blackboard` の事実に対応する変数、今の事実の上書き、カメラ、有効なシチュエーションを 1 つのレシピにする。

`StageReport`: レシピの `id`、解いた回かどうか (`cleared`)、手順の数・省いた数、マウントしたシーンの数・使い回した解析の数、読んだアセットの数・使い回した数・読んだファイルの数 (`files_read`)・読んだバイト数、準備の時間 (ms)・当てた時間 (ms)・かかった境目の数、失敗の一覧 (`fatal` が真ならそこで止まった)。

実装で決めたところ: `request` は、配るビルド・知らないシチュエーション・置き場の外を指すパスを、何も読まないうちに断って `false` を返す。対応表で `resolved` でないアセットは止めずに失敗として報告に残す (`fatal: false`。絵や音が 1 つ決まっていなくても場面は組める)。読めないシーンやアセットのファイルは、世界に触れる前にその回を止める (`fatal: true`)。`files_read` は「2 回目はファイルを読まない」を数で確かめるために足した。

### 5.6 約束 (壊してはいけないこと)

| 符号 | 約束 |
|---|---|
| `STG-INV-01` | `plan_stage` と `plan_clear` は純関数。同じ入力に同じ手順を返す |
| `STG-INV-02` | 再現の役が外すのは、自分がマウントしたシーンだけ |
| `STG-INV-03` | 読むファイルは置き場の下だけ。外を指すパスは読まずに誤りにする |
| `STG-INV-04` | 世界を書き換えるのは `tick_boundary()` の中だけ。準備は世界に触れない |
| `STG-INV-05` | 同じレシピを続けて 2 回要求したとき、2 回目はファイルを 1 つも読まず、手順は全部「省いた」になる |
| `STG-INV-06` | `request_clear` のあと、キャスト・変数・カメラは再現の前の値に戻る |
| `STG-INV-07` | `ERGO_SITUATION_DEV` の無いビルドでは、再現の役は作れても何もしない (要求は失敗を返す) |

## 6. ゲームとのつなぎ (`ergo_situation_link`)

ヘッダ `include/ergo/situation/link.h`。`ergo_scene_link` と同じ作り (WS のクライアント、送る口を差し替えられる、`poll()` が tick の境目で適用する)。オプションは `ERGO_BUILD_SITUATION_LINK`。

```cpp
class Link {
public:
    bool connect(const std::string& host = "127.0.0.1", uint16_t port = 5170, const std::string& path = "/situation/ws");
    void disconnect();
    bool is_connected() const;
    void set_app_name(std::string app);
    void attach(Runtime* runtime, Facts* facts, StageDirector* director);   // director は無くてよい
    void set_reload(ReloadFn fn);          // 「定義を読み直す」が来たときにホストが行う処理
    std::size_t poll();                    // 届いた要求を当て、状態を送る。tick の境目で 1 回
    void set_transport(SendHook hook);     // テスト用
    bool receive(const std::string& frame);
};
```

### 6.1 取り決め (`/situation/ws`、JSON、1 フレーム 1 通)

ゲーム → Studio:

| `type` | 中身 |
|---|---|
| `hello` | `app`、`proto: 1`、`caps` (`pin`・`preview`・`stage`・`goto`・`capture`・`reload` のうち対応するもの)、`set_hash` |
| `state` | レイヤーごとの有効・候補・ピン留め、定義ごとの三値と足りない事実、事実の一覧 (上書きの印付き)、全部のキーの値 (`values`) とその tick に変わったキーの名前 (`changed`)、再現の段階。tick の番号は入れない (入れると毎 tick 中身が変わり、「変化があったときだけ送る」にならない)。途中からつないだツールが全部の値を知れるよう、値は変わったものだけでなく全部を送る |
| `ack` | `seq`、`ok`、`error` |
| `stage_report` | `phase`、`report` (`StageReport`) |
| `stage_captured` | `seq`、レシピの JSON |

Studio → ゲーム (どれも `seq` を持つ。ゲームは必ず `ack` を返す):

| `type` | 中身 |
|---|---|
| `pin` / `unpin` | `layer`、`id` |
| `preview` / `preview_clear` | `values: {key: value}` |
| `fact_override` / `fact_clear` | `facts: {fact: value}` / `facts: [name]` (空なら全部) |
| `stage` | `recipe` にレシピの JSON そのもの (ゲームはファイルを読みに行かない)。`type`・`seq` とレシピの項目が混ざらないよう、1 つの項目に入れる |
| `stage_clear` | — |
| `capture_stage` | `id`、`situation` |
| `reload` | — (ホストが `set_reload` で渡した処理を呼ぶ) |

- `state` は変化があった tick と、変化が無くても 500 ms に 1 回送る。1 通の上限は 256 KiB。超える分 (事実の一覧) は切り詰めて `truncated: true` を付ける。
- 受け取る 1 通の上限は 1 MiB。壊れた JSON、知らない `type`、上限を超えた通は当てずに `ack {ok:false}`。
- 要求は届いた順に覚え、`poll()` でまとめて当てる。覚える数の上限は 256。超えたら新しいものを断る。
- Studio からファイルの場所は送らない (レシピは中身を送る)。ゲームが読むのは、ゲームが自分で決めた置き場の下だけ。

## 7. 例 (`examples/situation_stage`)

画面を持たないコマンド。`examples/situation_stage/data/` に架空の「港」の定義 (場所 2 件・天気 2 件・出来事 1 件)、シーン 3 つ、再現レシピ 3 つ、対応表、小さなアセット (合成した数百バイトのファイル) を置く。

- 引数なし: 定義を読み、決まった事実の列を流して、tick ごとの有効なシチュエーションと変わったキーを標準出力へ出す。続けて 3 つのレシピを順に再現し、もう一度同じ順に再現して、1 回目と 2 回目の `StageReport` を並べて出す。最後に同じレシピを続けてもう一度要求し (手順が 0 になる)、再現を解いて、世界が再現の前に戻ったことを出す。
- `--check`: 引数なしと同じ走行をし、決まった結果 (tick ごとの有効なシチュエーション、2 周目に読んだファイルが 0、共通のシーンが外れない、解いたあと元に戻る) と違えば終了コード 1 を返す (実装で足した。ほかの例と同じく CTest に `--check` で登録するため)。
- `--data <dir>` で別のデータの置き場を使う。データは `data/situation/` (定義の一式)・`data/scenes/`・`data/assets/` に分けて置く (8.1 のプロフィールの 3 つの項目と同じ分け方)。
- `--studio <host:port>`: Studio につなぎ、要求を待つ (tick は 60 Hz の壁時計)。
- CMake のオプションは `ERGO_BUILD_EXAMPLES` に従う (今の例と同じ)。

## 8. Studio の `situation` プラグイン (PR B)

置き場は `tools/studio/plugins/situation/`、登録は `tools/studio/builtin_plugins.cpp`、タブは `tools/studio/views/situation_view.{h,cpp}`。仕様は `spec/feature/tool/situation.md`。

### 8.1 設定

プロフィール (`*.studio.json`) に足す項目:

```json
"situation": {"dir": "data/situation", "scenes": "data", "assets": "assets"}
```

- どれもプロフィールの `root` からの相対パス。`dir` が無いプロフィールではプラグインは「設定なし」を返し、タブは設定の書き方だけを出す。
- フォルダを要求の中身で受け取る口は作らない (読める場所はプロフィールで決まる)。

### 8.2 HTTP (`/situation/api/...`)

| 経路 | 何をするか |
|---|---|
| `GET  set` | レイヤー・キー・事実・定義の一覧 (状態と所見の数付き) |
| `GET  situation?id=` | 定義 1 件、その所見、その再現レシピの一覧、`needs` と対応表の状態 |
| `POST situation` | 定義 1 件を保存 (検査で誤りがあれば保存せず所見を返す)。新規と上書き |
| `POST situation/delete` | 定義 1 件を消す (再現レシピが指していれば断る) |
| `GET  check` | 全体の検査の所見 |
| `GET  stages` / `POST stage` / `POST stage/delete` | 再現レシピの一覧・保存・削除 |
| `GET  lock` / `POST lock/assign` | 対応表と、人の手での割り当て (`asset`、`file` か `name`)。`by: human` で書く |
| `GET  files?kind=scenes\|assets&q=` | 置き場の下のファイルの一覧 (割り当てとレシピの入力の候補。最大 500 件) |
| `POST export` | 配る用の書き出しを `<dir>/out/situation.pack.json` に書く |
| `GET  live` | つながっているゲームの一覧と、それぞれの最新の `state`・`StageReport` の履歴 (20 件) |
| `POST live/pin` `live/unpin` `live/preview` `live/preview_clear` `live/fact` `live/stage` `live/stage_clear` `live/capture` `live/reload` | つながっているゲーム 1 つ (`app`) へ要求を中継し、`ack` を待って返す (2 秒で時間切れ) |

- 書き込みの口は `plugins/common/mutation_guard` を通し、`src/studio/ingress/remote_scope.cpp` の `kLocalOnly` に `/situation` を足す (遠隔からは読めるが書けない、の区別が要るなら読む口だけを外へ出す。既定は丸ごとローカルだけ)。
- ファイルの読み書きは `plugins/common/safe_path` を通す。書くのは `<dir>` の下だけ。保存は一時ファイルに書いてから置き換える。
- `live/stage` は、保存済みのレシピの `id` を受け取り、Studio がファイルを読んで中身をゲームへ送る。`live/capture` で届いたレシピは、利用者が名前を付けて保存するまでファイルにしない。
- 試し (`live/preview`) と保存 (`POST situation`) は別の経路。試した値を保存するには、タブで「この値を定義に書く」を押す (差の一覧を見せ、選んだキーだけを書く)。
- 用途定義 `tools/studio/domains/game.json` と `cglive.json` に `situation` を足す。

実装で決めたこと (PR B。正本は `spec/feature/tool/situation.md`):

- **保存を断る誤りの範囲**。「検査で誤りがあれば保存しない」を、保存する `id` についての誤りと、保存の前には無かった誤りに限った。
  置き場のほかのファイルに前からある誤りまで含めると、壊れた置き場を 1 件ずつ直す保存が全部断られるため。
- **`POST situation` の `create`**。新規のとき `create: true` を付け、同じ `id` があれば 409 にする (新しく作るつもりの上書きを防ぐ)。
- **`live/fact` の体**。上書きは `{facts: {...}}`、解除は `{clear: [...]}` (空は全部解除) とし、経路は 1 つのままにした。
  事実の上書きには専用の `caps` が無いので、`pin` で見る。
- **設定なしの返事**。`GET set` だけ 200 の `{configured: false, how}` を返し、ほかのファイルの経路は 409。
- **`GET files?kind=scenes`** は `*.scene.json` だけを出す。リンクはたどらず、載せない。
- **`POST export`** は、全体に誤りがあるときは書かずに 422 を返す。
- **組むビルド**。`ergo_situation` を組むビルドにだけ入る (`ERGO_STUDIO_HAS_SITUATION`)。`asset_import`・`sonus` と同じ形。
- **タブのファイル**。`situation_view.{h,cpp}` のほかに、再現・アセット・ライブの区画を `situation_view_live.cpp`、
  画面に依らない判断を `situation_view_model.{h,cpp}` に分けた (1 ファイル 1 責務、判断を窓なしでテストするため)。

### 8.3 タブ

| 区画 | 出すもの | できること |
|---|---|---|
| 一覧 | レイヤーごとの定義 (名前・優先度・所見の数・`needs` の不足の数)。つながっていれば、有効・候補・ピン留めの印 | 選ぶ、新しく作る、消す、検査、書き出し |
| 詳細 | 説明 (`describe.summary`・タグ)、条件 (節の木と、今の三値・足りない事実)、キーごとの値 (既定値との差、範囲) | 条件と値の編集、保存、試し、試した値を定義に書く、ピン留め |
| 再現 | その定義のレシピの一覧、最後の結果 (手順・省いた数・読んだ数・ms)、1 回目と 2 回目の比較 | 再現、解く、今の状態をレシピに保存、レシピの編集 |
| アセット | `needs` と対応表の状態 (`resolved` / `ambiguous` / `missing`)、実物 | 置き場のファイルから手で割り当てる |
| ライブ | つながっているゲーム、事実の一覧 (上書きの印)、変わったキー | 事実の上書きと解除、定義の読み直し |

ゲームがつながっていないとき、試し・ピン留め・再現のボタンは押せない状態にし、理由 (「ゲームがつながっていません」) を出す。ゲームの `caps` に無い操作も同じ。

- 実装では、押せない操作はボタンの代わりに理由の付いた行 (`再現 (押せません: ゲームがつながっていません)`) で出す。
  画面の部品 (`ui::ViewBuilder`) に押せないボタンが無く、部品を足すのはこの PR の範囲を超えるため。
- 「消す」は一覧ではなく詳細の区画に置いた (選んだ定義にだけ効くことが分かるように)。

## 9. 登録するところ

`tests/test_module_catalog.cmake` が見る場所を同じ PR で更新する。

| PR | 更新するもの |
|---|---|
| A | `CMakeLists.txt` (`ergo_situation`・`ergo_situation_stage`・`ergo_situation_link`、オプション `ERGO_BUILD_SITUATION`・`ERGO_BUILD_SITUATION_STAGE`・`ERGO_BUILD_SITUATION_LINK`)、`module_list.yaml` と `module_list.md` (`extra_targets` に stage と link)、`README.md`、`spec/setup/config-reference.md`、`spec/feature/module/situation.md`、`spec/domains/` (新しいドメイン `situation` にするか既存に入れるかは `spec/architecture/domains-and-ux.md` に従う。新設なら `.anatomia/layers.json` も)、`spec/feature/module/scene.md` (`for_each_scene`)、`examples/CMakeLists.txt` |
| B | `tools/studio/plugins/situation/`、`tools/studio/builtin_plugins.cpp`、`tools/studio/views/`、`tools/studio/domains/*.json`、`tools/studio/README.md`、`src/studio/ingress/remote_scope.cpp`、`spec/feature/tool/situation.md`、`module_list.yaml` の `tool_plugins`、プロフィールの形の文書 |

依存: `ergo_situation` → `ergo_common`。`ergo_situation_stage` → `ergo_situation`・`ergo_scene`・`ergo_cast`・`ergo_blackboard`・`ergo_resource`。`ergo_situation_link` → `ergo_situation`・`ergo_situation_stage`・`ergo_common_ws` (PRIVATE)。公開ヘッダは全部 `include/ergo/situation/` の下に、ソースは 3 つのターゲットとも `src/situation/` の下に置く (目録の検査が 1 モジュール 1 フォルダで見るため)。

- `ergo_net` というモジュールは無い。WS のクライアントは `ergo_common_ws` (`ergo::common::ws::Client`) にあり、`ergo_scene_link` もこれを使っているので、同じものを使う。
- ドメインは新設せず、既存の `scene-composition` に入れた (場面の定義とその再現は「シーンの組み立て」の範囲。`spec/architecture/domains-and-ux.md` の表に足した)。`.anatomia/layers.json` には `situation` の 3 つのフォルダを足した。
- `ERGO_MODULE_SET=mechanics` では 3 つのオプションとも OFF にした (`cmake/ErgoModuleSets.cmake`)。`ergo_situation_stage` が `ergo_scene`・`ergo_cast` を使い、どちらも `mechanics` に入っていないため。

## 10. テスト (書くもの)

| 置き場 | 見ること |
|---|---|
| `tests/situation/test_condition.cpp` | 三値の表、欠けた事実、型違い、`in` の範囲、入れ子の上限 |
| `tests/situation/test_selection.cpp` | 優先度と `id` の順、入りと出の待ち、ばたつかないこと、`page` 単位、ピン留め |
| `tests/situation/test_blend.cpp` | 上のレイヤーが勝つ、既定値へ戻る、`linear` と `step`、遷移の途中の向き直し、試しの優先 |
| `tests/situation/test_load_check.cpp` | 各形式の読み込み、壊れた JSON、所見の符号 `SIT-C01`〜`C09`、知らない項目を保って書き戻す、書き出しに開発用の項目が入らない |
| `tests/situation/test_stage_plan.cpp` | `STG-INV-01`・`02`、手順の順、差分 (共通のシーンを残す)、解く手順 |
| `tests/situation/test_stage_director.cpp` | `STG-INV-03`〜`07`、使い回し (2 回目に読まない)、上限で捨てる、途中の失敗、今の状態の保存 → 読み直して同じ |
| `tests/situation/test_link.cpp` | 取り決めの往復 (送る口を差し替えて)、壊れた通・大きすぎる通・あふれ、`ack` |
| `tests/studio/test_studio_situation.cpp` (PR B) | 各経路、置き場の外への書き込みを断る、検査で誤りのある保存を断る、中継と時間切れ、設定なしのプロフィール |

テストを書くところまでが実装の範囲。実行は人の指示があったときだけ行う。

## 11. 受入条件

| # | 条件 | 確かめ方 |
|---|---|---|
| T-1 | 例の定義で、事実の列に対して有効なシチュエーションと指示が決まったとおりに出る | `test_selection`・`test_blend`、例の出力 |
| T-2 | 欠けた事実で条件が成り立った扱いにならない | `test_condition` |
| T-3 | 同じレシピの 2 回目の再現がファイルを読まず、手順が全部省かれる | `test_stage_director`、例の 2 回目の報告 |
| T-4 | 3 つのレシピを行き来しても、共通のシーンが外れない | `test_stage_plan`、例の報告 |
| T-5 | 再現を解くと、キャスト・変数・カメラが前の値に戻る | `test_stage_director` |
| T-6 | 置き場の外を指すレシピと対応表は読まれず、誤りが返る | `test_stage_director`、`test_studio_situation` |
| T-7 | 配るビルド (`ERGO_BUILD_SITUATION_LINK=OFF`) でピン留め・試し・上書き・再現が効かない | 構成を変えたコンパイルと `test_stage_director` の該当の組 |
| T-8 | Studio のタブで、定義の作成 → 検査 → 保存 → 再現 → 試し → 値を定義に書く、が通る | 例を `--studio` でつないで人が操作 (起動は人の指示があったとき) |
| T-9 | ゲームがつながっていない・対応していない操作が、理由付きで押せない状態になる | `test_studio_situation`、タブ |
| T-10 | `test_module_catalog` が見る登録が全部そろっている | 登録の一覧 (9 章) との突き合わせ |

## 12. 決めずに置いたこと

- 準備を別スレッドで行うこと。今回は境目ごとの時間の上限で分ける方法だけを入れる。再現の時間を測ってから決める。
- 絵 (Pictor) と音 (Sonus) へ指示を当てる標準の役。今回は指示を出すところまでで、当てるのはホスト。
- 再現レシピを記録から自動で作ること (S2 の区切りができてから)。
