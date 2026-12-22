# ergo_ui_kit モジュール定義

> 状態: 実装済みのモジュールに後から付けた仕様書のひな形 (2026-10-14)。
> 公開ヘッダ (`include/ergo/ui_kit/`) とテスト (`tests/ui_kit/`) から読み取れる範囲だけを書いている。
> 足りない節は次に手を入れる人が埋める。

## 概要

リテインドモードの UI コンポーネントフレームワーク。 ノードのツリー (Frame / Text /
Image / Shape / NineSlice) を `uidoc.json` から読み込み、 毎フレーム
レイアウトを解決して GPU に依存しない描画リスト (`DrawCmd` の配列) を出す。
描画そのものは Pictor の `UIRenderer` が受け持ち、 本モジュールはツリー・レイアウト・
入力ディスパッチ・アニメーションを受け持つ。

レイアウトは auto-layout (横 / 縦、 gap・padding・主軸 / 交差軸の整列、 Fixed / Hug / Fill)
と、 親が auto-layout でないときのピン留め (constraints) の 2 通り。
Fill の軸も内容の大きさを自然な大きさとして測り、 Hug の親はそれを数える。 Hug の親の中の Fill の子は
自然な大きさのまま置く (広げる余白が無いため。 以前は 0 につぶれ、 子の押下も届かなかった)。

`ergo_ui` (SVG ラスタ + 9-slice の部品) と `ergo_ui_layout` (データ駆動のレイアウト +
バインド) とは層が違う。 `ergo_ui_layout` はプリミティブの描画に本モジュールを使う側
(`spec/feature/module/ui_layout.md`)。

## カテゴリ

UI

## 所属ドメイン

`ui-layout` (`spec/domains/ui-layout.domain.json`)。

## 必要なデータ

- `uidoc.json`: `root` ノード 1 つ。 ノードは `name` / `kind` / `w` / `h` / `layout` /
  `style` / `text` / `children` を持つ。 `serialize_document` で同じ形に書き戻せる。
- ビューポートの大きさ (既定 1280x720)。
- ホストが毎フレーム渡すポインタ状態 (`PointerInput`)。

## 依存

- C++17 標準ライブラリ (`<functional>` / `<string>` / `<unordered_map>` / `<vector>`)
- `ergo_common` (JSON の読み書き)、 `ergo_io` (ファイル読み込み)
- テスト: mini-gtest (`ergo_gtest_main`)

GPU・Pictor には依存しない。

## 変数

- ロード済みの `Document` (ノードのツリー。 解決後の矩形・不透明度・パスを各ノードに持つ)
- ビューポートの幅と高さ
- 直近の描画リスト
- 進行中のアニメーション (ノードのパス・プロパティ・始点・終点・長さ・経過・イージング)
- ノードのパスごとのイベントハンドラ
- 今回と前回のポインタ状態、 ホバー中・押下中のノードのパス

## 作業

### 入力

- `load_document(path, doc)` / `parse_document(json, doc)` → `UIContext::set_document(doc)`
- `UIContext::set_viewport(w, h)`
- `UIContext::feed_input(PointerInput)`: 次の `update` でヒットテストとイベント発火に使う
- `UIContext::on(path, EventKind, handler)`: PointerEnter / Exit / Down / Up / Click
- `UIContext::animate(path, AnimProp, to, duration, easing)` / `stop_anim(path)`
- `UIContext::set_rect_override(path, Rect)` / `clear_rect_override(path)` / `clear_rect_overrides()`: 矩形の上書き (下記)

### 出力

- `UIContext::draw_list()`: Rect / NineSlice / Text / Image / PushClip / PopClip の描画コマンド
- イベントハンドラの呼び出し。 起点のノードから祖先へバブリングし、
  `Event::propagate = false` で止まる
- `serialize_document(doc)`: `uidoc.json` の文字列

### タスク

`UIContext::update(dt)` が 1 フレームの処理をすべて行う。 順番はアニメーションを進める →
レイアウトを解決する → 矩形の上書きを当てる → 入力をディスパッチする → 描画リストを作る。 スレッドは持たない。

### 矩形の上書き

ライブレビューの配置のツール (`ergo_live_review_ui_kit`) が、 部品を試しに動かすために使う。
上書きはプロセスの中だけのもので、 文書 (`uidoc.json`) には書かない。

- キーはノードのパス (`find` と同じ `Root/hud/hp_bar` の形)。 同じパスにもう一度置くと値を置き換える。
- 当てるのはレイアウトを解決した後。 上書きしたノードは指定の矩形 (ビューポートの座標) に置き、
  その子孫はその矩形の中でレイアウトし直す (auto-layout も constraints も)。
- 祖先の上書きから先に当てる (置いた順によらない)。 子孫の上書きは祖先を動かした後の位置で勝つ。
- 見つからないパスと、 非表示のノードの上書きは持ったまま当てない (ツリーが変わって現れたら当たる)。
- 上書きが 1 件も無いときは、 今までとまったく同じ結果になる。
- ヒットテストと描画リストは上書き後の矩形を使う。

## テスト

`tests/ui_kit/test_ui_kit.cpp`:

- `uidoc.json` を読むとツリーができる
- 縦 / 横の auto-layout で子が正しい位置と大きさに置かれる (整列・stretch を含む)
- 描画リストに矩形と文字が出る
- 書き出して読み直すと同じツリーになる
- 不透明度のアニメーションが目標値まで進む
- クリックがノードに届き、 親へバブリングする

`tests/ui_kit/test_ui_kit_overrides.cpp` (矩形の上書き): 上書きが無いと同じ結果、 ノードと子孫が動く、 auto-layout の子が新しい枠の中に並ぶ、 祖先が先 (置いた順によらない)、 同じパスは最後の値、 消すと元に戻る、 知らないパスは何も変えない、 ヒットテストが上書きに従う。
