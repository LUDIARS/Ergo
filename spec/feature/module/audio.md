# Audio モジュール定義

## 位置付け

**`ergo_audio` はゲーム SE / BGM のための SDK ファサード**。`ergo_sound`
(コア音響エンジン) の後段に置くのではなく、**横並びの独立ライン**として
運用する。両者の関係は以下の通り:

- `ergo_sound` = Ergo のコア柱 (レンダリングと同格の主要実装)。自前実装。
- `ergo_audio` = FMOD 等プロ向け SDK への抽象。ゲーム FX 用の便利ライン。

詳しくは [`sound.md`](sound.md) の「位置付け (Core Pillar)」節を参照。
本モジュールは **ミドルウェア / SDK 差替えに焦点を当てた** 薄いラッパで
あり、音響表現の新規機能は原則 `ergo_sound` 側に実装する。

## 概要

ゲーム効果音/BGM の再生を担当する **バックエンド抽象ラッパー**。既定の
バックエンドは **FMOD Core** (proprietary SDK, 無償インディー利用枠で
カバー可)。SDK が環境に無いときは自動的に **Dummy バックエンド** に
フォールバックして no-op 動作 (ビルドは通り、ログのみ残す)。

`ergo_sound` が自前デコーダ/ミキサの **コア音響エンジン** なのに対し、
本モジュールは **プロ向け SE 管理の本番ライン**。数百音同時 / 3D
ポジショナル / DSP チェーン / イベントベース再生を将来的に担う。両者は
**用途で棲み分ける** — 音楽ゲーム / BPM 同期 / DSP 研究は `ergo_sound`、
ゲーム SE / BGM / FMOD イベントバンクは `ergo_audio`。

### バックエンド

| `ERGO_AUDIO_BACKEND` | バックエンド | 仕様 |
|---|---|---|
| `auto` (既定) | FMOD (見つかれば) / Dummy | この文書 |
| `fmod` | FMOD Core (SDK 必須) | この文書 |
| `dummy` | Dummy (no-op) | この文書 |
| `sonus` | LUDIARS Sonus (`ERGO_SONUS_DIR` のソースを取り込む。WAV のみ。明示したときだけ) | [`../../module/audio_sonus.md`](../../module/audio_sonus.md) |
| `miniaudio` | miniaudio (固定した版を取得、SDK 不要。明示したときだけ。取得できなければ構成エラー) | この文書 |

どのバックエンドでも `Engine` の契約 (引数・戻り値・失敗のしかた) は同じ。Sonus 版に固有の設定は
`ergo/audio/sonus_options.h` (Sonus 版でだけ定義)。

## カテゴリ
システム

## 所属ドメイン
オーディオ / ゲーム FX

## 必要なデータ
- サウンドファイル (WAV / OGG / FMOD FSB 等、FMOD がデコードする形式)
- ホスト側のボリューム / ピッチパラメータ
- (将来) 3D ポジション、ミキサグループ、FMOD Studio イベントバンク

## 依存
- C++17 標準ライブラリ
- **FMOD Core API** (`fmod.hpp`, `fmodL.lib` / `fmod.lib`, `fmod.dll`)
  — `FMOD_SDK_DIR` 環境変数または `cmake -DFMOD_SDK_DIR=<path>` で位置指定
- 無い場合は **Dummy バックエンド** に自動切替 (ビルド成立)
- (テスト) mini-gtest

## 変数
- `Engine` シングルトン
  - `backend_name_` : "FMOD" | "Dummy"
  - `initialized_`   : bool
  - `fmod_system_`   : `FMOD::System*` (FMOD バックエンドのみ)
  - サウンドハンドル → 内部リソースへのマップ
- サウンドハンドル (uint32_t, 0 = invalid)
- チャンネル (現状 one-shot 再生のみ)

## 作業

### 入力
- `Engine::initialize()` — バックエンド選択 + FMOD::System_Create 相当
- `Engine::load_sound(path)` — WAV/OGG をロードしハンドルを返す
- `Engine::load_sound_pcm(samples, sampleCount, sampleRate)` — メモリ上の float mono PCM
  (Figmentum などが実行時に合成した波形) から音を作る。`samples` はコピーするので呼び出し後に
  解放してよい。未初期化・null・0 サンプル・`sampleRate <= 0`・バックエンドが作れないときは 0
  (FMOD は `OPENMEMORY | OPENRAW` の PCMFLOAT mono、Sonus は static user buffer、miniaudio は
  再生ごとに読み位置を分けたバッファ、Dummy はハンドルを発番してログ)
- `Engine::play(handle, vol, pitch)` — one-shot 再生
- `Engine::update()` — 毎フレーム呼び出し (FMOD のコールバック処理)
- `Engine::shutdown()`

### 出力
- 成否 `bool` / ハンドル `SoundHandle`
- `backend_name()` でランタイムに現在のバックエンドを問い合わせ可能

### タスク
- FMOD バックエンド:
  - `FMOD::System` 作成 → `init(128, FMOD_INIT_NORMAL)`
  - サウンドは `FMOD_DEFAULT` (メモリロード)、必要なら `FMOD_CREATESTREAM`
  - play はチャンネル ID を管理せず fire-and-forget (one-shot)
- Dummy バックエンド:
  - ロードはハンドル連番発行、再生はログ出力のみ
- ダミープラグ (リンクのみ用) は本モジュールでは不要 (Dummy が常時提供)

## テスト (Dummy バックエンド)

- `initialize` / `shutdown` のライフサイクル
- 存在しないパスへの `load_sound` は 0 (invalid) を返す (Dummy はパス
  検証を行わず成功させる — FMOD バックエンドはファイル存在チェック)
- `play(INVALID)` は早期 return で安全
- `update()` は複数回呼んでも安全
- `backend_name()` が "Dummy" を返す (SDK 無し環境)

## FMOD 利用条件 (ライセンス)

FMOD は **プロプライエタリ**。無償利用枠:
- 個人 / インディー: 年間売上 $200k 未満
- 配布物にクレジット表記。表記はホスト (ゲーム) の配布物側で行う。Ergo は
  FMOD SDK を同梱しないので `THIRD_PARTY_NOTICES.md` には載せない

本リポジトリは FMOD SDK を **同梱しない**。ユーザが別途 firelight.com
からダウンロードし、パスを通す運用:

```
# Windows
setx FMOD_SDK_DIR "C:/Program Files (x86)/FMOD SoundSystem/FMOD Studio API Windows"
```

CMake 再構成後は FMOD バックエンドが自動選択される (`ergo_audio: backend =
FMOD (<FMOD_LIBRARY のパス>)` がログに出る。Dummy のときは `ergo_audio: backend =
Dummy (set FMOD_SDK_DIR + reconfigure for FMOD)`)。

### ランタイム DLL の配置

FMOD ライブラリは DLL (Windows) / .so (Linux) / .dylib (macOS) を実行時に
要求する。ホスト側の CMake では以下のヘルパ関数で exe の隣に DLL を
staging できる:

```cmake
add_executable(mygame ...)
target_link_libraries(mygame PRIVATE Ergo::audio)
ergo_audio_stage_runtime(mygame)  # POST_BUILD で FMOD DLL をコピー
```

ヘルパはホストの `CMakeLists.txt` (ホストのスコープ) から呼ばれる前提で、
Ergo のディレクトリ変数は読まず、`ergo_audio` ターゲットのプロパティだけを読む。
構成時に FMOD を選んだ `ergo_audio` は `ERGO_AUDIO_BACKEND` (`fmod` / `dummy`) と
`ERGO_RUNTIME_FILES` (FindFMOD が import ライブラリの隣で見つけた DLL / .so /
.dylib) を持つ。

| 状況 | 挙動 |
|---|---|
| Dummy バックエンド | 何もしない (黙って戻る) |
| FMOD + ランタイム解決済み | `POST_BUILD` で `$<TARGET_FILE_DIR:mygame>` へ `copy_if_different` |
| FMOD + ランタイム未解決 | `WARNING` (構成時の `ergo_audio` 側でも `WARNING`)。黙って no-op にしない |
| `ERGO_BUILD_AUDIO=OFF` / ターゲット未定義 | 構成エラー (理由を表示)。関数自体は常に定義される |

Linux / macOS のビルドツリーでは FMOD ライブラリへのフルパスリンクが RPATH に
入るため staging しなくても起動できるが、配布物には staging (またはホスト側の
インストール手順) が要る。回帰テストは `test_audio_stage_runtime`
(`tests/audio/test_audio_stage_runtime.cmake`、偽の FMOD SDK を作ってホストから
呼ぶ)。
