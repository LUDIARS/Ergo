# figure_stage

見た目ごと書き出したモデル (`.ergofig` か `.fig`、 `spec/feature/module/figure.md`) を、 `FrameComposer` の
ゲームループに出す見本。 モデルのファイルはこのリポジトリに入っていない。

```sh
ergo_example_figure_stage --figure exports --prefix hero   # フォルダを見張る
ergo_example_figure_stage --figure hero.ergofig --stage --perspective
ergo_example_figure_stage --figure hero.ergofig --shot out.png --size 600x1000 --yaw 30
```

動いている間に書き出し直すと、 止めずに見た目が入れ替わる。 読めないファイルなら、 理由を出して
今の見た目のまま続ける。

| 操作 | |
|---|---|
| 左ドラッグ / ホイール | 回す / 寄る |
| ← → | 動きを替える |
| C | 書き出した時のカメラ |

`--stage` は `ergo_render` の箱と床を置き、 前後が合うことを見る。 `--bench 60` は 60 枚の平均の時間。
初めて見る式の組み立てに `glslc` (Vulkan SDK) を使い、 結果を `figure_cache/` に残す。
