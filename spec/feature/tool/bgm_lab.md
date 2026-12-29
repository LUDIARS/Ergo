# BGM 調整室 (`bgm_lab` プラグイン) {#SPEC-ergo-bgm-lab}

依頼 (2026-12-29, K.M): 「オルゴールの音源の波形やゆらぎ、強さを調整できるようにする」「いまの Artifact の UI をベースに Ergo Studio に組み込める形で調整する」「全ての BGM をインタラクティブミュージック化する」。

Sonus の楽譜データ (Sonus 設計書 8.8、1 曲 10,000 バイト以下) の BGM を、ゲームと同じ再生器でブラウザの中で鳴らして調整する。

## 構成

| 部分 | 場所 | 役割 |
|---|---|---|
| プラグイン | `tools/studio/plugins/bgm_lab/bgm_lab_plugin.{h,cpp}` | ページと曲のデータを返す。音色の調整値を保存する |
| ページ | `tools/studio/plugins/bgm_lab/page/` (`index.html`・`bgm.css`・`app.js`・`engine.js`) | 実行ファイルに埋め込む (`ergo_embed_text`) |
| 再生器 | `tools/studio/plugins/bgm_lab/engine/` (`engine.cpp`・`build.sh`) | Sonus の `music/src/score` を WebAssembly にして `page/engine.js` を作る。Studio のビルドには要らない |

曲・声・つなぎは作品のもので、Ergo には入れない。`ERGO_BGM_DIR` のフォルダの `songs.json` を読む。

## ページ

- 曲を選ぶと、つなぎの曲を挟んで次の曲へ移る (`snd_score_player_change_song`)。移る時は「次の小節の頭・次の拍・すぐ」。
- 演出に合わせて移る: `opening` があれば、押した時点から演出の時間割どおりのつなぎを鳴らす (`follow_tempo = 0`)。
- レーンを押すとパートが出入りする。「この音だけ聴く」「試し弾き」で 1 つの音だけにできる。
- 音色 (`snd_score_tone`): 部分音 8 本の強さ、強さ、明るさ、ゆらぎ、ビブラート、立ち上がり、余韻、弾く音、うなり、強弱のつきかた。

## songs.json

`title`・`notice` (クレジットを含む)・`tune` (最初に選ぶパート)・`instruments` (`snd_score_instrument` を並べたものの base64)・`tones` (初期の調整値)・
`songs[]` (`tab`・`name`・`desc`・`bytes`・`beats`・`entry` (入る拍)・`room`・`score`・`way` (その曲へのつなぎ)・`sections`・`moods`・`parts[]`)・
`opening` (`score`・`seconds`・`from`・`to`・`note`・`cues[] = [秒, 名前]`)・`audition` (`name`・`score`)。`score` と `way` は楽譜データの base64。

`tones.json` は `{"<パート名>": {"level_db": n, "partial_db": [n × 8], ...}}`。ゲームは同じ値を `snd_score_player_set_tone` に渡す。

## 不変条件

### BGM-INV-01 ページは自分のオリジンのファイルだけを読む {#SPEC-ergo-bgm-lab-csp}

`content-security-policy` は `sfx_lab` と同じ形に、再生器のための `'wasm-unsafe-eval'` だけを足す。インラインのスクリプトと `style` 属性を使わない。

### BGM-INV-02 書くのは tones.json だけ {#SPEC-ergo-bgm-lab-write}

変更は `POST /bgm_lab/api/tones` だけで、変更系の防御 ([ST-INV-03](studio.md#SPEC-ergo-studio-guard)) を通る。書き込み先は設定だけで決まり、本文からパスを受け取らない。
数値と 8 個までの数値の列のほかは保存しない (64 KiB まで)。

## 範囲外

- 動いているゲームの音をその場で変えること (Sonus のライブリンクに音色の種別が無い)。
- 作曲と楽譜の編集。

## テスト

`tests/studio/test_studio_bgm_lab.cpp`: ページの MIME・CSP・インラインの無いこと、設定が無いときの 404 / 503、曲に保存済みの調整値が入ること、保存と読み戻し、壊れた本文・別サイト・GET 以外の拒否。
