# Ergo Studio の UI を Tela で描く (窓とブラウザ)

設計: `spec/plan/2026-11-23-studio-on-tela.md` (段 3)。Tela 側は Tela `spec/plan/2026-11-23-web-renderer-and-studio.md`
(部品と文字入力・`Tela::Web` は Tela #4105、GPU 描画 `Tela::Gpu` は Tela #4111)。

Studio の UI は 1 つの宣言 (`tela::Document`) にまとめ、それを画面ごとの `tela::Runtime` が配置・入力・フォーカス・
スクロールする。画面は Studio の窓 (Tela の GPU バックエンド) と、ブラウザのページ (`/shell/`) の 2 種類。

## 取り込み (ビルド)

| 構成 | 窓 | ブラウザ (`/shell/`) |
|---|---|---|
| `ERGO_TELA_SOURCE_DIR` が空 (既定) | 今までの ui_kit の窓 (`src/studio/shell/`) | 無い |
| `ERGO_TELA_SOURCE_DIR=<Tela>`、Pictor なし | 無い (ヘッドレス) | ある |
| `ERGO_TELA_SOURCE_DIR=<Tela>` + `ERGO_PACKAGES=pictor` (Vulkan SDK) | Tela の GPU 描画 (`Tela::Gpu`) | ある |

- 段 3 では **Tela の取り込みは任意** とする。Tela が無い構成でも Studio はこれまでどおりビルドでき、窓も
  テストもそのまま動く。段 4 (旧 UI 層の撤去) で必須にする。
- Tela は `add_subdirectory` で取り込む (`cmake/ErgoTela.cmake`。ライブレビューの UI と共通。Odeum と同じ口)。Tela のテストと例は
  ビルドしない (`EXCLUDE_FROM_ALL`、`BUILD_TESTING=OFF`)。
- Tela は C++20 で、公開ヘッダーも C++20 の書き方 (`operator==` の default、指示付き初期化子) を使うため
  C++17 では読めない。そこで Tela のヘッダーを読むターゲットだけを C++20 にする: `ergo_studio_tela`・
  `ergo_studio_tela_window`・`ergo_studio`・`test_studio_tela`。ビュー (`tools/studio/views/`) と
  `ergo_studio_ui` は C++17 のまま (Tela を知らない)。
- Tela の Pictor アダプタは Pictor を **ファイル** として探す (`find_library`) ため、この構成で作る `pictor`
  ターゲットをそのまま渡せない。`pictor` の出力先を `<build>/_tela_pictor/<config>/` に固定し、そのファイルを
  Tela に渡して、Tela の GPU ターゲットを `pictor` の後にビルドさせる。パッケージハブ (`ERGO_PACKAGES=tela`) で
  Tela がすでにターゲットとしてある場合は、それをヘッドレスで使う (GPU なし)。

## 宣言 (`src/studio/tela/`)

- ビューの公開の形 (`ViewBuilder` のメソッド) は変えない。`ViewBuilder` は描き手に依存しない `ViewNode` の木
  (`include/ergo/studio/ui/view_node.h`) を作り、それを 2 つの書き出しが描く:
  - `ui_kit_emitter` — Tela なし構成の窓 (今までの見た目)
  - `tela_emitter` — `tela::Document`
- 対応 (`tela_emitter.cpp`):

| ViewBuilder | Tela |
|---|---|
| `title` / `label` / `muted` / `paragraph` / `wrapped` / `clipped_label` / `field` | `text` (大きさは `text_scale`) |
| テーマの ok / warn / error の色の `label` | `status` (good / warning / bad)。Tela の text には色の指定が無い |
| `button` | `button` |
| `text_field` / `secret_field` / `text_area` | `text_field` (`secret`) / `text_area`。値はビューの `std::string`、`on_change` で書き戻す |
| `list_item` / `slider` / `status` / `separator` | 同名 |
| `spacer` | 空の `text` (高さだけ) |
| `row` / `panel` | `panel` (`Flow::row` / `Flow::column`) |
| `video` (新設) | `video` |
| タブの中身全体 | `scroll` |

- ID は node の名前をつないだパス (`content/<プラグイン id>/panel0/button2`)。タブごとに `content/<id>` の
  下に入るので、スクロール位置とキャレットはタブごと・画面ごとに残る。
- Tela の row は幅 0 の子に残りの幅を全部渡すため、row の子には文字幅から求めた自然な幅を与える
  (文字幅は Tela と同じ見積もり: ASCII 0.55 em、それ以外 1 em)。
- `ViewBuilder::node()` は `ViewNode&` を返す (固定幅 `width`、`align_start`、`fill`)。Tela では
  `align_start` と `fill` は描かない (パネルの色は 1 つ)。
- `ViewBuilder::name_next(name)` で次の要素の名前を決められる (ページのスクリプトとテストが探す)。

## ランチャー

段 2 (Studio の Web サーバ化、[ergo.md](ergo.md) の「Web サーバ」) から、**窓はランチャーだけ**、機能の画面は Web 側だけ。

- ランチャー ([ergo.md](ergo.md) の「ランチャー」) があるとき、窓 (Tela の窓は `ScreenAccess::window` の宣言、
  ui_kit の窓は `StudioApp`) はいつも **ランチャーだけ** を宣言する (id `launcher` の scroll。タブ一覧 `tabs` と
  `content/*` は出さない)。行のボタンは「リモート開発サーバ起動」(要素名 `devserver`) と、配信中の行の「停止」
  (`devserver-stop`)。上に Web サーバの状態 (手元の URL、遠隔が有効なら転送先と公開名・tailnet 名の URL) を出す。
  窓が見るのは `project::IDevServerControl` だけ (Web サーバの中身を知らない)。
- ブラウザのページ (`ScreenAccess::local` / `published`) は、プロジェクトが開くまでランチャー (行は「開く」、要素名 `open`)、
  開いた後は上に帯 (id `project`、高さ 48: 名前・root・「ランチャーへ戻る」) とタブ一覧と中身。
- ランチャーの revision (一覧の変化と開閉) と Web サーバの revision (起動・停止) が変わったら作り直す。
  `/api/launcher/open` で別の画面から開いたときも全画面が切り替わる。
- 遠隔の口から開いたページのランチャーには「一覧から外す」と「追加」を宣言しない (手元の口だけの操作)。
- ランチャーを渡さない構成 (テスト・埋め込み) は従来どおり最初からタブを出す。

## 画面ごとの Runtime

- `StudioDeclaration` が宣言を持つ。作り直すのは: 操作 (ボタン・一覧・入力・スライダー) の後、表示中の
  ビューの revision が変わったとき、概要タブと汎用タブのヘルスの定期更新 (1 秒)。表示中のタブも宣言の
  一部なので、どの画面で選んでも全画面で同じタブになる。
- `ScreenHub` が新しい宣言を各画面の `Runtime` に渡す。値の正本はプラグイン (ビュー) なので、どの画面で
  変えても全画面に出る。フォーカス・キャレット・スクロールは画面ごと。
- すべて 1 つの UI スレッドで動く (ビューの callback もそこで走る)。窓があるときは窓のループ、
  無いとき (ヘッドレス) は main スレッドが 16 ms ごとに `ScreenHub::pump()` を回す。

## ブラウザ (`/shell/`)

| 経路 | 内容 |
|---|---|
| `GET /shell/` | ページ (canvas、`tela.js`、`shell.js`) |
| `GET /shell/tela.js` | Tela の `web/tela.js` (ビルド時に実行ファイルに埋め込む) |
| `GET /shell/shell.js` | ページのスクリプト (`src/studio/tela/page/shell.js`) |
| `WS /shell/ws` | ページ 1 枚 = `tela::Runtime` 1 つ + `tela::WebSession` 1 つ |

- `shell` はプラグイン id として予約済み (`is_reserved_plugin_id`)。経路は `ShellRoutes` がプラグインホストの
  前に置く。
- 接続元の検査は Web サーバの入口の確認 ([ergo.md](ergo.md) の「口と入口」: 手元の口は Host と Origin、遠隔の口は
  公開名なら Cloudflare Access のヘッダー、tailnet 名なら `Tailscale-User-Login`)。
- 同時に開けるページは 8 枚まで。9 枚目は 1013 で閉じる。入力の大きさの上限は Tela の `WebLimits` の既定。
- **遠隔の口から開いたページ** (`ScreenAccess::published`。Host ではなく、ページの `/shell/ws` を受けた口で決める)
  では、変更系が loopback に限られるタブ (`studio` / `lesson`、`mutation_guard.h`) の中身を操作できない:
  ボタン・一覧・入力・スライダーの操作を宣言に入れず、タブの先頭に「公開名からはこのタブを操作できません」と出す。
  タブの切り替えはできる。ビューはプラグインの API をプロセス内から loopback の名前で呼ぶため、この判定は宣言の側で行う。

## 追加したタブ

- **アセット** (`assets` プラグイン、`tools/studio/views/assets_view.cpp`): プロフィールの assets のフォルダを
  選び、フォルダを順にたどる (種類・大きさ・更新時刻)。文字のファイル (data / shader / glTF) は中身を出す。
  画像は一覧に出すが、画像そのものはまだ描けない (Studio に画像のデコーダが無い)。
- **遠隔プレイ** (`play` プラグイン、`tools/studio/views/play_view.cpp`): 目標の選択・ビルド・実行・停止・
  ログ・操作ボタン・映像。映像は `video` 要素で、見ている間は stream キーが `play:<目標名>` になる。
  - ブラウザでは `shell.js` がそのキーを見て `/play/ws` (シグナリングは今のまま) で WebRTC をつなぎ、
    `tela.js` の `attachStream` で映像を重ねる。映像の上のポインタ・ホイール、映像を押した後のキー、
    操作ボタン (要素 id の末尾 `/key-<名前>`) の押す・離すは同じ `/play/ws` でゲームへ送る
    (play プラグインは映像を見ている接続からの入力だけを受ける)。
  - 窓には WebRTC が無いので、枠と「映像はブラウザの Studio (/shell/) に出ます」を出す。

## テスト

`tests/studio/test_studio_tela.cpp` (`ERGO_TELA_SOURCE_DIR` があるときだけ):
ViewBuilder が作る `tela::Document` の形 (部品の種類・ID・値・Layout)、タブの切り替えと作り直し、
窓とページの 2 つの Runtime で値が揃いフォーカスは別なこと、ページの入力 (`/shell/ws` の受け渡し) で
callback が走ること、`/shell/` の配信と接続数の上限、遠隔の口のページで loopback 限定タブが操作できないこと
(口で決まり Host では決まらないこと)、ページはランチャーだけで始まり開くと帯とタブになること (遠隔のページには外す・
追加が無いこと)、窓はランチャーのままで行のボタンが Web サーバを起動・停止すること。
Tela なし構成の既存テスト (`test_studio_ui` など) は ui_kit の書き出しを通して従来どおり。

窓とブラウザでの実際の見た目・操作感 (文字の位置、GPU 描画、WebRTC の映像) は人間の確認として残す。

## 段 4 (この段ではしない)

`web` プラグインの HTML ページ、`src/studio/shell/` の ui_kit 描画・フォントアトラス・文字の canvas、
`ergo_studio_ui` の `ui_kit` 依存 (`ui_kit_emitter`・`StudioApp`) を消し、Tela の取り込みを必須にする。
<!-- Ergo Studio project and scene workspace -->

### プロジェクト選択とシーン

最近のプロジェクトの一覧から選択すると、選択行は即時に切り替わり、詳細領域にパス・様式・起動履歴を表示する。
開いた直後のシーンビューはシーンカメラから見たゲーム空間を全面に描く。小窓は描画領域の上に重ね、開閉時にもカメラの構図を維持する。左上にシーン名、上辺に再生・進行状態・ライティング反映、右下にライトの強さを置く。中央にはゲーム空間を残す。Web とネイティブで同じ操作を使う。

|操作|ゲーム側の責務|表示と確認条件|
|---|---|---|
|編集|シーンのカメラ・形状・配置・ライトの強さを供給する。ゲーム時間は進めない。|簡易材質で描く。ライトの調整は再生やゲームの再ビルドを待たずに反映する。|
|再生|選択したシーンのドライバでシミュレーションを進める。|同じ領域に動作サンプルを表示する。停止時は編集していたシーンとカメラに戻る。|
|ライティング反映|選択中の進行状態に対応する実ゲームの描画経路でフレームを生成する。|同一カメラ・同一状態のゲーム出力と照合する。状態でシェーダやライトが変わる場合だけプルダウンを表示する。|

シーン名や進行状態の候補、ドライバ、実シェーダの選択はタイトル側が所有する。ドライバや実描画出力が利用できない場合は該当操作に理由を表示する。小窓の操作を背面のゲーム操作へ伝播させない。
ネイティブの Tela 窓では詳細の切替時に背景色を 120 ms で薄くする。位置と入力領域は即時に確定する。
ランチャーの「動きを減らす」を有効にするとそのセッションの遷移を即時にする。
時間は Studio の設計値。対応関係を保つ考え方は Heer と Robertson の視知覚実験を応用し、動きの無効化は W3C の指針を参照した。
[Heer & Robertson (2007)](https://idl.uw.edu/papers/animated-transitions) · [W3C SC 2.3.3](https://www.w3.org/WAI/WCAG22/Understanding/animation-from-interactions)

#### ネイティブ窓でのシーン編集

ローカルのプロジェクトを開くと、Tela 窓はコンテンツ領域全体にシーンカメラの編集用メッシュを描く。「ランチャーへ戻る」から従来のサービス操作に戻れる。再度「シーンビューを開く」を選べる。ブラウザのタブ選択とネイティブの小窓の状態は個別に保持する。

カメラと編集用形状の入力は Web の軽量表示と共通。クリップと深度判定をワーカースレッドで行い、光の強さを変えたときは可視面の拡散光の係数を再利用する。描画の長辺は最大 960 ピクセル。実ゲームの確認には、選択したシーンのプロフィールに登録したドライバまたはライティング用ターゲットを使う。Windows では、再生またはライティング反映を操作した後、プロフィールが指定したゲーム窓のクライアント領域を DWM で Studio 内に表示する。同名の可視窓が複数あるときは選択不能と表示する。入力はゲーム窓が受け取る。ほかの OS ではターゲットのゲーム窓を使う。Web は既存の WebRTC で対象の映像と操作を扱う。
