# ergo_hot_reload モジュール定義

> 初版: 2026-12-20。ANA (Agent-Native Architecture) 段階導入の Track A。
> 試遊の「待ち時間ゼロ」(表側: 設定のホットリロードと薄い DLL / .so の差し替え) を担う。
> 裏側の統合検査 (シナリオ記録と再生検証) は Track B で足す。

## 概要

ゲームロジックを共有ライブラリ (「ホットモジュール」) に切り出し、実行中に作り直した
ものへ差し替えるためのホスト側ランタイム。ゲームの状態 (`GameState`) はホストが持ち、
モジュールは状態を持たない関数の集まりにする。差し替えは **次の tick の境目** で行い、
状態はそのまま引き継ぐ (入力の最初から再生し直さない)。

ホストとモジュールの境界は C ABI のヘッダ 1 枚 (`include/ergo/hot_reload/ergo_hot_api.h`)
だけで、モジュールが include する Ergo のヘッダもこれだけ。エンジンの機能 (ログ・入力・
乱数・設定値・イベント) は関数ポインタの表 `ErgoHostApi` でモジュールに貸す。

読み込んだモジュールは使う前に検査する (ABI の安全弁)。`abi_version` / `state_size` /
`state_align` のどれかがホストと食い違うモジュールは採らず、古いモジュールがそのまま
動き続ける。この 3 つの食い違いはホスト側の作り直し (フルビルド) でしか解けないので、
報告に `needs_full_rebuild` を立てて裏側のフルビルドへ回す。

設定値 (調整用 JSON) も同じ流儀で、tick の外で読み込んで検査し、tick の境目で入れ替える。

## カテゴリ

システム

## 所属ドメイン

observability (実行中のアプリの観測と調整)。開発時のライブコーディング用で、出荷物には入れない想定。

## 必要なデータ

- ホットモジュールのビルド成果物 (`<名前>.dll` / `<名前>.so`)。`ergo_add_hot_module()` で作る
- 影コピーの置き場 (`HostOptions::shadow_dir`)。無ければ作る
- 調整用 JSON (任意): 数値だけの平らなオブジェクト。例 `{"gravity": -30, "jump_speed": 12.5}`。
  真偽値は 0 / 1、それ以外の値は無視する。1 MiB まで

## 依存

- `ergo_common` (JSON の読み取り)
- OS の動的ローダ (Windows: `LoadLibraryExW`、それ以外: `dlopen`。`${CMAKE_DL_LIBS}`)
- モジュール側は `ergo_hot_api.h` だけ (C のヘッダ。C++ ランタイムの一致を求めない)

## オプション

`ERGO_BUILD_HOT_RELOAD` (既定 **OFF**)。標準ビルドに動的ローダを入れないためのオプトイン。
引き継ぎ書では `ERGO_ENABLE_HOT_RELOAD` と書かれていたが、モジュールのスイッチは
`ERGO_BUILD_<名>` という一覧の約束 (`test_module_catalog` の C2) に合わせた。

## 変数

- `HotModuleHost`: 実行中の世代 (`current_`)、検査済みで境目を待つ世代 (`pending_`)、
  ホストが確保した状態 (`state_size` バイト、`state_align` 境界)、世代番号
- `ConfigStore`: 現在の値と、境目を待つ値
- `FileWatch`: 最後に報告した (更新時刻, サイズ) と、落ち着くのを待っている (更新時刻, サイズ)

## 作業

### 入力

```cpp
HotModuleHost host({"build/landing_game.dll", "build/.hot", {sizeof(GameState), alignof(GameState)}}, api);
FileWatch module_watch("build/landing_game.dll");
FileWatch config_watch("tuning.json");
host.load_initial();                                         // 第 1 世代 + init_state
for (std::uint64_t tick = 1;; ++tick) {
    if (module_watch.poll()) report(host.stage_reload());    // tick の外: 読み込みと検査
    if (config_watch.poll()) config.stage_file("tuning.json", error);
    report(host.apply_pending());                            // tick の境目: 差し替え
    config.apply_pending();
    host.tick(tick, 1.0f / 60.0f);
}
```

- `load_initial()`: 第 1 世代を読み、状態を確保して `init_state` を呼ぶ (1 回だけ)
- `stage_reload()`: 今のビルド成果物を次の世代として読み込み、検査する。動いているモジュールと
  状態には触らない。成功なら `Pending` (先に待っていた世代と入れ替わる)、失敗なら `KeptOld`
- `apply_pending()`: tick の境目。待っている世代に差し替えて `on_reloaded` を呼び、古い世代を外す
- `tick(tick, dt)`: 動いているモジュールを 1 tick 進める

### 出力

`ReloadReport` (`status` / `code` / `message` / `needs_full_rebuild` / `generation`)。

| `code` | 意味 | `needs_full_rebuild` |
|---|---|---|
| `ok` | 採用した (`Applied` / `Pending`) | — |
| `copy_failed` | ビルド成果物を影コピーできない (まだ無い・書き込み中で読めない) | false |
| `load_failed` | 共有ライブラリとして読めない | false |
| `no_entry_point` | `ergo_hot_get_module_v1` を公開していない | false |
| `no_module` | 入口が null を返した | false |
| `missing_function` | `init_state` か `tick` が null | false |
| `abi_version_mismatch` | `ergo_hot_api.h` の版が違う | **true** |
| `state_size_mismatch` / `state_align_mismatch` | 状態の型が変わった | **true** |

`KeptOld` のときは古いモジュールが同じ状態のまま動き続ける。

### タスク

- **影コピー**: ビルド成果物はそのまま読み込まない。Windows では読み込み中の DLL が
  ロックされて次のビルドが上書きできず、それ以外では読み込み中のライブラリの上書きは
  未定義動作になる。世代ごとに `<shadow_dir>/<stem>.gen<N><ext>` へ写してから読み、
  世代を外すときに消す
- **境目だけで差し替える**: モジュールへの呼び出しが進行中でない tick の間でだけ、
  古い世代を外す
- **状態は引き継ぐ**: `init_state` は第 1 世代だけ。差し替え後は `on_reloaded` (任意) が 1 回呼ばれる
- **ファイルの監視**: `FileWatch` は (更新時刻, サイズ) が `settle_polls` 回続けて
  変わらなくなってから 1 回だけ変更を報告する (リンカやエディタの書きかけを読まない)。
  削除は報告せず、戻ってきたら報告する

### ホットモジュールの約束 (`ergo_hot_api.h`)

- 状態はホストが持つ。モジュールは static / グローバル変数を持たず、自分のコードや
  データへのポインタを状態に入れない (差し替え後にぶら下がる)
- エンジンの機能は `ErgoHostApi` だけで使う。`ErgoHostApi` のポインタと `ctx` は
  呼び出しの間だけ有効
- Ergo の静的ライブラリをリンクしない。`world_time::Engine::instance()` のような
  プロセス状態 (シングルトン) が、ホストと世代ごとに別々にできてしまう。
  `ergo_add_hot_module()` (`cmake/ErgoHotModule.cmake`) が configure の最後に検査し、
  `ergo_*` をリンクしたホットモジュールを構成エラーにする

```cmake
ergo_add_hot_module(landing_game SOURCES game/landing_game.cpp)   # landing_game.dll / .so
```

### プラットフォーム別タスク

- Windows: `LoadLibraryExW` (`SetThreadErrorMode` でエラーダイアログを出さない)
- それ以外: `dlopen(RTLD_NOW | RTLD_LOCAL)`

## テスト

- `test_hot_reload_module_check`: 検査の各コードと `needs_full_rebuild` の切り分け
- `test_hot_reload_file_watch`: 初期状態は報告しない・落ち着くまで待つ・元に戻った変更は
  報告しない・削除は黙って受け、戻りを報告する
- `test_hot_reload_config_store`: 数値と真偽値の読み取り・境目でだけ反映・壊れた JSON は
  今の値を保つ・新しい設定は丸ごと置き換える
- `test_hot_reload_host`: 実物の共有ライブラリ (`tests/hot_reload/fixtures/counter_module.cpp` を
  v1 / v2 / 各種の不正で作り分けたもの) で、
  - 差し替え後も状態が続く (v1 で 4 まで数えた値が v2 の歩幅で 14 になる)・`init_state` は 1 回・
    `on_reloaded` は 1 回
  - 検査の通らないモジュール (状態サイズ・境界・ABI 版・入口なし・壊れたファイル・成果物なし)
    では古いモジュールが同じ状態で動き続け、影コピーが残らない
  - 実行中にビルド成果物を消せる (そのまま読み込んでいない)
  - 設定値は境目でだけモジュールに届く
