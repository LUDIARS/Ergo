# モジュールセット (`ERGO_MODULE_SET`)

Ergo のモジュールを名前付きの組で選ぶ。目的は、ゲームロジックだけを描画・音声・ネットワークなしで
ビルドし、その「入っていないこと」を検査で保証すること。Agent-Native Architecture (ANA) の
段階導入の Track 0 (前提検証) で入れた。後続のホットリロード (Track A) とシナリオ検証 (Track B) は、
この組の上で動くことを前提にする。

## 組

| 値 | 内容 |
|---|---|
| `full` (既定) | 各 `ERGO_BUILD_<名>` の既定値のまま。今までのビルドと同じ |
| `mechanics` | 下の 15 モジュールだけ ON。他の `ERGO_BUILD_<名>` (付随ターゲット・examples・ベンチ・dummy を含む) は OFF |

`mechanics` のモジュール (`cmake/ErgoModuleSets.cmake` の `ERGO_MECHANICS_MODULES` が正本):

`input` / `frame` / `log` / `io` / `world_time` / `blackboard` / `health` / `score` / `combo_counter` /
`timing_judge` / `character` / `math` / `physics2d` / `resource` / `live_review`

`live_review` は core だけが組の保証に入る (描画・Tela・curl・例外なし、EG-LR-7)。curl の送信 `ergo_live_review_http` は `http` を外すので作られない。
Tela をリンクする `ergo_live_review_ui` / `_surface` / `_overlay` は、Tela が見つかればこの組でも作られるが、
`ergo_module_set_verify()` の検査の対象から外す (`ERGO_MECHANICS_VERIFY_SKIP`)。`ergo_live_review_input` は `input` (この組にある) だけに依存する。
`ergo_live_review_ui_kit` は `ui_kit`、`ergo_live_review_overlay` は `render` と `tela_layer` が要るので、この組では
`ERGO_BUILD_UI_KIT` / `ERGO_BUILD_RENDER` / `ERGO_BUILD_TELA_LAYER` を ON にしたときだけ作られる (`examples/live_review_demo` も同じ)。

外したもの: `render` / `particle` / `gpu_particle` / `ui` / `ui_kit` / `ui_layout` / `vector` /
`tela_graph` / `tela_layer` / `render_viz` / `graph_layout` (描画・可視化)、`audio` / `sound` (音声)、`bind` / `actor` /
`cast` / `scene` / `custos` / `http` と付随の `*_link` / `log_live` (ネットワーク・Studio 連携)、`studio`、
`profile` / `perf`、`package_*`、`shuriken_migrator`。

## 使い方

```bash
# Windows (clang-cl。vcvars64.bat を通したシェルで、LLVM の clang-cl / lld-link が PATH にあること)
cmake --preset mechanics-clang-cl
cmake --build --preset mechanics-clang-cl
ctest --preset mechanics-clang-cl

# Linux (clang + libc++。libc++-dev / libc++abi-dev / libunwind-dev と compiler-rt を clang の版で入れておく)
cmake --preset mechanics-clang
cmake --build --preset mechanics-clang
ctest --preset mechanics-clang
```

ホストから取り込むとき:

```cmake
set(ERGO_MODULE_SET mechanics)
add_subdirectory(<ergo>)
target_link_libraries(mygame PRIVATE ergo_physics2d ergo_health)
```

- 組が変えるのは **既定値だけ**。すでに定義された `ERGO_BUILD_<名>` (`-D`・プリセット・ホストの `set()`)
  は上書きしない。`mechanics` に 1 つ足したいときは `-DERGO_BUILD_SCENE=ON` のように並べてよい
  (ただし下の検査は足したものにも掛かる)。
- 既存のビルドディレクトリで組を切り替えても、キャッシュに残った `ERGO_BUILD_<名>` はそのまま。
  組を変えるときは新しいビルドディレクトリで構成する。
- コンパイラは clang (Windows は clang-cl) を使う。gcc の構成は使わない。

## 検査

`mechanics` では次の 2 段で「入っていないこと」を確かめる。

1. **CMake のグラフ (configure 時)**: `ergo_module_set_verify()` が `mechanics` の各ライブラリの
   リンクの閉包 (`LINK_LIBRARIES` / `INTERFACE_LINK_LIBRARIES` を再帰、`$<LINK_ONLY:...>` も辿る) を見て、
   Pictor / Visus / Vulkan / GLFW / Tela / FMOD / Sonus / miniaudio / curl / Portus / `ws2_32` と、
   Ergo の描画・音声・ネットワークのターゲット (`ergo_render*` / `ergo_audio` / `ergo_sound` /
   `ergo_common_ws` など) に届けば **構成エラー** (届いた組をすべて 1 つのメッセージに並べる)。
2. **実行ファイル (ctest)**: `ergo_mechanics_probe` (全 `mechanics` ライブラリをリンクし、600 tick を
   ヘッドレスで回して終わる) を作り、次の 2 本を登録する。
   - `mechanics_probe`: 実行して結果行 (`mechanics_probe ticks=600 ...`) を出すこと
   - `mechanics_runtime_deps`: `llvm-objdump -p` で読んだ取り込み先の共有ライブラリ (PE の DLL / ELF の
     NEEDED / Mach-O の dylib) に、描画・ウィンドウ・音声のもの (Vulkan / D3D / DXGI / GL / GLFW / SDL /
     X11 / Wayland / Metal / FMOD / Sonus / miniaudio / XAudio / DirectSound / winmm / ALSA / Pulse /
     CoreAudio など) が無いこと。取り込みが 1 つも読めないときも失敗にする
   - `llvm-objdump` はコンパイラの隣から探す。無ければ `mechanics_runtime_deps` を登録せず STATUS で知らせる
     (`ERGO_LLVM_OBJDUMP` で場所を渡せる)

## Track 0 の計測 (2026-12-20)

基準: Ergo main `cd22973` / Pictor main `1f73de5`、Windows 11、パッケージ・ハブは互換モード M0
(`pictor=absent, tela=absent`)。

| 構成 | クリーンビルド | ctest | プローブの取り込み | プローブの起動から終了まで |
|---|---|---|---|---|
| `mechanics-clang-cl` (Windows、clang 22.1.1、lld-link) | 123 ステップ、約 20 秒 | 53 / 55 (下記) | CRT (`msvcp140` / `vcruntime140` / `api-ms-win-crt-*`)・`kernel32` だけ | 45 KB。初回 18.7 ms、続く 30 回の中央値 9.9 ms (p90 10.4 ms) |
| `mechanics-clang` (WSL Ubuntu 24.04、clang 18.1.3、libc++) | 成功 | 55 / 55 | `libc++` / `libc++abi` / `libunwind`・OS の `libc` / `libm` だけ | 44.9 KB。初回 8.1 ms、続く 30 回の中央値 5.7 ms (p90 6.5 ms) |

- 600 tick のシミュレーション自体は 0.04〜0.1 ms。時間はプロセスの起動から終了までの壁時計で、OS の
  ファイルキャッシュを消していないので厳密な冷間起動ではない (WSL は `/mnt/e` 上の実行で `date` の分も含む)。
- Windows の 2 本の失敗は、この変更を入れていない main を同じ clang-cl 構成で組んでも同じように落ちる既存の問題:
  `test_host_consume` (入れ子の構成に C コンパイラが渡らず、`clang.exe` に MSVC 形式のフラグが付く) と
  `test_lorica_applied` の `FortifySource` (clang-cl での Lorica の想定)。
- 事前の参考 (MSVC 19.52。今はコンパイラを clang に限るので参考値): 取り込みは同じく CRT と `kernel32` だけで、
  描画・音声系は 0 件。起動の中央値 9.8 ms。
- Linux は LLVM のランタイム (libc++ / compiler-rt / libunwind / lld) でリンクし、GCC でビルドされた
  `libstdc++` / `libgcc_s` を使わない。既定の clang のままだとこの 2 つを取り込む。

## Track A への申し送り

`ergo::frame::Counter` と `ergo::world_time::Engine` はプロセス単位のシングルトン (`instance()`) で、
状態をライブラリの静的記憶域に持つ。ホットリロードするゲーム DLL がこれらの静的ライブラリをリンクすると
ホスト側と別の実体が二つできる。DLL からは関数ポインタ表 (`ErgoHostApi`) 経由で使い、DLL がリンクしてよい
ライブラリを許可リストで制限する。
