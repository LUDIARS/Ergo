# situation_stage

シチュエーション (`ergo_situation`) と再現 (`ergo_situation_stage`) を、画面を持たないコマンドで確かめる例。
データは架空の「港」。仕様は [`spec/feature/module/situation.md`](../../spec/feature/module/situation.md)。

## 何が入っているか

| 置き場 | 中身 |
|---|---|
| `data/situation/` | 定義の一式: `set.json`・`keys.json`・`facts.json`・`assets.lock.json`、`situations/` (場所 2 件・天気 2 件・出来事 1 件)、`stages/` (再現レシピ 3 件) |
| `data/scenes/` | シーン 3 つ。`harbor` は 3 つのレシピが共通で使う |
| `data/assets/` | 対応表が指す小さなファイル。中身は合成した文字の列で、本物の音や絵ではない |
| `harbor_world.*` | この例の「ゲーム」。シーングラフ、キャスト (`dock`)、変数 2 つ、毎 tick の事実 |
| `session.*` | 定義・Runtime・StageDirector を 1 つのデータの置き場から組み立てる |
| `scripted_run.*` | 引数なしの走行 |
| `studio_mode.*` | `--studio` の走行 |

## 使い方

```bash
ergo_example_situation_stage                       # 決まった事実の列を流し、続けて 3 つのレシピを 2 周再現する
ergo_example_situation_stage --check               # 同じ走行をし、期待と違えば終了コード 1
ergo_example_situation_stage --studio 127.0.0.1:5170   # Ergo Studio の situation プラグインにつなぎ、要求を待つ (60 Hz)
```

- 引数なしの出力の前半は、tick ごとの有効なシチュエーションと、その tick に変わったキーの値。
- 後半は再現の報告。1 周目は読んだファイルの数とバイト数が出る。2 周目は同じ 3 つを同じ順に再現し、
  読んだファイルが 0 になる (解析済みのシーンと読み込み済みのアセットを使い回す)。
  共通のシーン `harbor` はレシピを行き来しても外れない。最後に同じレシピをもう一度要求し、手順が 0 になるのを出す。
- 終わりに再現を解き、キャストと変数が再現の前の値に戻ったことを出す。
- `--studio` は `ERGO_BUILD_SITUATION_LINK=ON` のビルドだけで使える。`OFF` のビルドでは再現も効かない (配るビルドの形)。
- `--data <dir>` で別のデータの置き場を使う。既定はソースツリーの `data/`。
