# Figmentum で作った効果音 (Sonus バックエンドのテスト用)

`test_ergo_audio_sonus` の `SonusEngine.PlaysAFigmentumSound` が、Figmentum の物理モデルで作った
効果音を ergo_audio の Sonus バックエンドで鳴らせることを確かめるのに使う
(Figmentum `spec/feature/audio-editor.md`: 確定波形は Figmentum の C++ が作り、ゲームでは ergo_audio が鳴らす)。

| ファイル | 作り方 | 形式 | SHA-256 |
| --- | --- | --- | --- |
| `impact_glass.wav` | `figmentum gen-sound impact --material glass --wav impact_glass.wav` (LUDIARS/Figmentum `ea37f66`, Release, Windows x64) | PCM 16-bit, mono, 44100 Hz, 86162 frames (1.95 s) | `c81956583b974821a0dffc8b1e2a0b5b3d30939f0a59faa8fdae393d9bb535c7` |

作り直すときは同じコマンドで生成し、この表のコミット・ハッシュを更新する。テストは波形そのものではなく、
ファイルを読んだ値 (ピーク・長さ) と鳴らした結果を比べるので、作り直しでテストを書き換える必要はない。
