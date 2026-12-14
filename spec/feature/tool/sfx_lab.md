# 物理モデル効果音ラボ (`sfx_lab` プラグイン) {#SPEC-ergo-sfx-lab}

依頼 (2026-12-09, K.M): 「プロシージャルサウンドのデモは ErgoStudio に統合して欲しい。それと合わせて Fg でデモを Web 上で再生できるようにして欲しい」。
物理モデルで合成するプロシージャル効果音のデモ (9 音 × ドライ + 4 環境の反響) を、Ergo Studio の組み込みプラグインとして出す。
同じページは Figmentum の公開デモ `/procedural-sfx/` でも配る (Figmentum の `spec/feature/public-demo-gallery.md`)。

## 構成

| 部分 | 場所 | 役割 |
|---|---|---|
| プラグイン | `tools/studio/plugins/sfx_lab/sfx_lab_plugin.{h,cpp}` | ページのファイルを返すだけ (GET のみ、状態なし)。`GET /sfx_lab/api/health` |
| ページ | `tools/studio/plugins/sfx_lab/page/` (`index.html`・`lab.css`・`app.js`・`dsp.js`) | 実行ファイルに埋め込む (`ergo_embed_text`) |

ブラウザで `http://<addr>/sfx_lab/` を開く (Studio は起動時にこの URL をログに出す)。音の合成も反響の畳み込みも
ブラウザの中で行い、Studio のサーバーには何も問い合わせない。ネイティブの窓のタブは持たない。

## ページ

- 音は 9 種: 木の角材 (自由端の梁のモード + ヘルツ接触)、鉄板 (単純支持板のモード + 放射減衰)、ワイングラス (薄肉リングの縮退対)、
  弾むゴムボール (反発係数の衝突列)、転がる鉄球 (粗さの接触平滑化)、ドアのきしみ (スティックスリップ)、水滴と雨 (Minnaert 気泡)、
  電線の風切り音 (カルマン渦)。各音のパラメータをスライダーで変えると作り直す。
- 環境はドライと 4 種: 書斎・コンサートホール・コンクリートのトンネル (鏡像法の初期反射 + セイビンの式による帯域別の拡散テール)、
  屋外の谷 (地面反射と崖の往復エコー)。音源までの距離と反響量を変えられ、帯域ごとの RT60 を出す。
- 合成は `dsp.js` (依存なし、48 kHz。Node でも動く)。反響は `OfflineAudioContext` の `ConvolverNode`、再生は `AudioContext`、
  スペクトログラムを canvas に描く。

## 不変条件

### SFX-INV-01 ページは自分のオリジンのファイルだけを読む {#SPEC-ergo-sfx-lab-csp}

`content-security-policy` は `web` プラグインと同じ形 (`script-src 'self'`・`style-src 'self'`・枠の禁止)。ページは
インラインのスクリプトと `style` 属性を使わず、外部フォント・CDN を読み込まない。

### SFX-INV-02 変更系の API を持たない {#SPEC-ergo-sfx-lab-readonly}

GET 以外は 405。ページの状態 (選んだ音と環境) はブラウザの `localStorage` にだけ置く。

### SFX-INV-03 Fg と同じ合成コード {#SPEC-ergo-sfx-lab-same-dsp}

`page/dsp.js` は Figmentum の `web/procedural-sfx/dsp.js` と同じ内容を保つ。片方を直したらもう片方も同じ PR の組で直す。

## 範囲外

- Sonus (`sonus` プラグイン) での再生や、ゲームのサウンドへの書き出し。合成は JavaScript だけにあり、C++ への移植はしていない。
- 生成した音の WAV 保存 (元のデモの `render.js` は Node 用で、ここには入れない)。

## テスト

`tests/studio/test_studio_sfx_lab.cpp`: ページ・`dsp.js`・`app.js`・`lab.css` の MIME と中身、CSP ヘッダー、
ページにインラインのスクリプトや `style` 属性・外部 URL が無いこと、GET 以外の拒否、health、不明なパスの 404。
