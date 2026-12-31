# situation_observe

遊んだ記録から場面を切り出す流れ (`ergo_situation_trace` → 観察カード → `ergo_situation_cli`) を、画面を持たないコマンドで通す例。
場面は架空の「港」。仕様は [`spec/feature/module/situation_observe.md`](../../spec/feature/module/situation_observe.md)。

## 何が入っているか

| 置き場 | 中身 |
|---|---|
| `harbor_walk.*` | この例の「ゲーム」。市場 → 夕方の港 → 夜の港 (途中で雨) → 舟小屋 → 夜の港、と歩く 56 秒の台本。出す事実は区域と時刻だけで、雨と張りつめた場面は画面にしか出ない |
| `tiny_png.*` | 32×18 の色つきの絵を PNG にする (画像のライブラリは使わない) |
| `main.cpp` | 台本を `TraceWriter` に通して記録を作る |
| `data/run-01/` | できた記録 (`trace.jsonl`・`shots/`)、手で書いた観察カード (`observations.jsonl`)、境目の答え (`answers.json`) |
| `data/` | 分析の設定、語彙、`situation/` (レイヤー・キー・事実の一覧) |
| `data/expected/` | 期待の出力。`ergo_situation_cli --check` が比べる |

## 使い方

```bash
ergo_situation_cli --check                    # data/ を分析し、data/expected/ との差を見る
ergo_example_situation_observe --check        # 台本から記録を作り直し、data/run-01/ とバイト単位で比べる
```

自分で書き出して見るときは、`data/` を別の場所へ写して `ergo_situation_cli --root <写した場所>` を実行する (`<写した場所>/out/` にできる)。

## 見どころ

- **夜の港**は 2 回出てくるが、下書きも環境音の依頼も 1 つ。条件は `area.name` と `clock.hour` で書けた。
- **雨**は事実に出ていないので、道順の番号 (`route.step`) の範囲で書かれ、「仮」の印が付く。
- **張りつめた場面** (`tension-3`) は事実でも目印でも書けない。`analysis/missing_facts.json` に「ホストに出してほしい事実」として載る。
- カードには、わざと次のものを混ぜてある: 1 枚だけ市場と見まちがえたもの (多い方に寄る)、自信の低い時間帯 (使わない)、メニューが開いた画面 (切れない)、
  1 枚だけの霧 (短い区間として寄る)、語彙に無い語 (採らない)、`other` と書いたもの (語彙に足す候補として一覧に出る)。

記録やカードを変えたときは、期待の出力を人が読んで確かめてから、`ergo_situation_cli --out expected` で置き換える。
