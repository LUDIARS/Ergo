# 設定リファレンス (環境変数 / ビルドフラグ / ポート)

Ergo で実在する CMake オプション・環境変数・ポートの早見表。**CMake オプションの
一覧はこのページが正本** で、[build-cpp.md](build-cpp.md) などの用途別ガイドは
ビルドの形に関わるものだけを抜き出して説明する。出典ファイルを併記する。

ctest `test_module_catalog` (`tests/test_module_catalog.cmake`) は、
`CMakeLists.txt` / `third_party/dependencies.cmake` / `cmake/**/*.cmake` /
`cmake/packages/ergo-bootstrap.cmake.in` / `examples/CMakeLists.txt` で宣言された
`ERGO_*` のキャッシュ変数がすべてこのページに載っているかを検査する。

## CMake オプション

`-D<KEY>=<値>` で指定する (ホストからは `add_subdirectory(<ergo>)` より前に
キャッシュ変数として設定する)。宣言の正本は [`../../CMakeLists.txt`](../../CMakeLists.txt)
と、表の「出典」に挙げたファイル。

「トップレベル」は Ergo 自身を `cmake -S <ergo>` で構成した場合、「サブプロジェクト」は
ホストの `add_subdirectory` / FetchContent / `ergo_pkg` のブートストラップで取り込まれた
場合 (判定は `CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR`)。

「前提が満たされないとき」の意味:

- **構成エラー**: `FATAL_ERROR` で止まり、欠けている組み合わせをすべて 1 つのメッセージに並べる
  (`cmake/ErgoModuleRequirements.cmake`)。リンク時 (`cannot find -lergo_io` など) まで遅らせない
- **スキップ (STATUS)**: そのターゲットを作らず、`ergo_actor: requires ERGO_BUILD_BIND — skipped`
  のような STATUS 行を出す
- **宣言されない**: オプション自体が親モジュールのブロックの中で宣言されるので、親が OFF だと
  キャッシュにも現れない

| キー | 既定 | ビルドするもの / 効果 | 前提 | 前提が満たされないとき |
|---|---|---|---|---|
| **全体** | | | | |
| `ERGO_MODULE_SET` | `full` | モジュールの組の既定値: `full` (各 `ERGO_BUILD_<名>` の既定のまま) / `mechanics` (ゲームロジックの 14 モジュールだけを ON、描画・音声・ネットワーク・Studio などは OFF。configure でリンクの閉包を検査し、テスト ON なら `mechanics_probe` / `mechanics_runtime_deps` を足す)。すでに定義された `ERGO_BUILD_<名>` は上書きしない (`cmake/ErgoModuleSets.cmake`、[module-sets.md](module-sets.md)) | — | 他の値は構成エラー。`mechanics` のモジュールが描画・音声・ネットワークのターゲットへ届けば構成エラー |
| `ERGO_BUILD_TESTS` | トップレベル ON / サブプロジェクト OFF | モジュールテスト (CTest 登録) と `cmake -P` の検査テスト (`test_module_catalog` / `test_packages_*` / `test_host_*`) | — | — |
| `ERGO_BUILD_EXAMPLES` | トップレベル ON / サブプロジェクト OFF | `examples/` のヘッドレスな使用例 (`ergo_example_compose_loop`。テスト ON なら `example_compose_loop` / `example_compose_loop_trace` / `example_compose_loop_trace_json`) | `INPUT` / `CHARACTER` / `ACTOR` / `BIND` / `CAST` / `WORLD_TIME` / `HEALTH` / `COMBO_COUNTER` / `SCORE` / `TIMING_JUDGE` / `BLACKBOARD` / `LOG` / `FRAME` / `PROFILE` / `AUDIO` | スキップ (STATUS `skip example compose_loop: needs ...`) |
| `ERGO_EXCLUDE_FROM_ALL` | サブプロジェクトで ON / トップレベル OFF。`ERGO_BUILD_TESTS=ON` の間は効かない | Ergo のディレクトリに `EXCLUDE_FROM_ALL` を付ける。ホストの `all` にはホストがリンクしたものだけが入る (`ergo_pkg` CLI は `--target ergo_pkg_cli` で明示) | — | — |
| `ERGO_POSITION_INDEPENDENT_CODE` | ON | Ergo のスコープで `CMAKE_POSITION_INDEPENDENT_CODE` を設定する。静的ライブラリをホストの共有ライブラリ / プラグインにリンクできる | — | — |
| `ERGO_BUILD_DUMMY` | OFF | `ergo_<名>_dummy` (no-op 実装): `input` / `particle` / `bind` / `actor` / `sound` / `gpu_particle` / `frame` / `profile` / `log` / `io` / `world_time` / `blackboard` | 各モジュールの `ERGO_BUILD_<名>` | そのモジュールの dummy を作らない |
| `ERGO_BUILD_BENCHMARKS` | OFF | マイクロベンチ `bench_particle_cpu` / `bench_curve` (CTest には登録しない) | `GPU_PARTICLE` | 作らない (メッセージなし) |
| `ERGO_CXX_BASELINE` | OFF | `cmake/LudiarsCxxBaseline.cmake` (AIFormat/cpp の同期コピー) を include し、configure の最後に baseline 未リンクの `ergo_` target を WARNING で一覧する。C++20 移行まで既定 OFF ([cpp-rules.md](cpp-rules.md)) | — | — |
| **モジュール (`ERGO_BUILD_<名>`)** | | | | |
| `ERGO_BUILD_INPUT` | ON | `ergo_input` | — | — |
| `ERGO_BUILD_PARTICLE` | ON | `ergo_particle` | — | — |
| `ERGO_BUILD_GPU_PARTICLE` | ON | `ergo_gpu_particle` | — | — |
| `ERGO_BUILD_BIND` | ON | `ergo_bind` (`ergo_common` / `ergo_common_ws` をリンク) | — | — |
| `ERGO_BUILD_ACTOR` | ON | `ergo_actor` | `BIND` | スキップ (STATUS) |
| `ERGO_BUILD_CAST` | ON | `ergo_cast` | `ACTOR` + `BIND` | スキップ (STATUS) |
| `ERGO_BUILD_SCENE` | ON | `ergo_scene` | — | — |
| `ERGO_BUILD_SITUATION` | ON | `ergo_situation` と、テスト ON なら `test_situation_condition` / `_selection` / `_blend` / `_load_check` ([situation.md](../feature/module/situation.md))。`ERGO_MODULE_SET=mechanics` では OFF | — | — |
| `ERGO_BUILD_SOUND` | ON | `ergo_sound` | — | — |
| `ERGO_BUILD_FRAME` | ON | `ergo_frame` | — | — |
| `ERGO_BUILD_PROFILE` | ON | `ergo_profile` | — | — |
| `ERGO_BUILD_PERF` | ON | `ergo_perf` | — | — |
| `ERGO_BUILD_LOG` | ON | `ergo_log` | — | — |
| `ERGO_BUILD_IO` | ON | `ergo_io` | — | — |
| `ERGO_BUILD_AUDIO` | ON | `ergo_audio` (バックエンドは `ERGO_AUDIO_BACKEND`) | — | — |
| `ERGO_BUILD_WORLD_TIME` | ON | `ergo_world_time` | — | — |
| `ERGO_BUILD_BLACKBOARD` | ON | `ergo_blackboard` | — | — |
| `ERGO_BUILD_UI` | ON | `ergo_ui` | — | — |
| `ERGO_BUILD_CUSTOS` | ON | `ergo_custos` | — | — |
| `ERGO_BUILD_HEALTH` | ON | `ergo_health` | — | — |
| `ERGO_BUILD_SCORE` | ON | `ergo_score` | — | — |
| `ERGO_BUILD_COMBO_COUNTER` | ON | `ergo_combo_counter` | — | — |
| `ERGO_BUILD_TIMING_JUDGE` | ON | `ergo_timing_judge` | — | — |
| `ERGO_BUILD_CHARACTER` | ON | `ergo_character` | — | — |
| `ERGO_BUILD_MATH` | ON | `ergo_math` (**C++20**。リンクした側にも C++20 が伝わる) | — | — |
| `ERGO_BUILD_PHYSICS2D` | ON | `ergo_physics2d` (**C++20**) | `MATH` | 構成エラー |
| `ERGO_BUILD_RESOURCE` | ON | `ergo_resource` | `IO` | 構成エラー |
| `ERGO_BUILD_UI_KIT` | ON | `ergo_ui_kit` | `IO` | 構成エラー |
| `ERGO_BUILD_UI_LAYOUT` | ON | `ergo_ui_layout` | `IO` | 構成エラー |
| `ERGO_BUILD_VECTOR` | ON | `ergo_vector` | — | — |
| `ERGO_BUILD_RENDER` | ON | `ergo_render` (Vulkan 非依存部分は常に。実描画経路は `ERGO_RENDER_REQUIRE_REAL` の行) | — | — |
| `ERGO_BUILD_TELA_GRAPH` | ON | `ergo_tela_graph`。`Tela::Graph` ターゲットがあれば `ergo_tela_graph_tela` (C++20) も | — | — |
| `ERGO_BUILD_FIGURE` | ON | `ergo_figure` (見た目ごと書き出したモデル `.ergofig` を読む) と `test_figure_*`。描く側 `ergo_figure_render` は `ergo_render` の実描画経路があるときだけ、見本 `ergo_example_figure_stage` はさらに GLFW があるときだけ ([figure.md](../feature/module/figure.md)) | `ergo_io` | STATUS を出して作らない |
| `ERGO_BUILD_TELA_LAYER` | ON | `ergo_tela_layer` (Tela の runtime を GPU で描く `ergo_render` のレイヤー、C++20) と `test_tela_layer`。Studio の窓 (`ergo_studio_tela_window`) とライブレビューのオーバーレイ (`ergo_live_review_overlay`) が使う ([tela_layer.md](../module/tela_layer.md)) | `Tela::Gpu`・`ergo_render` の実描画経路・Pictor・GLFW | STATUS を出して作らない (Studio の窓とオーバーレイも作られない) |
| `ERGO_BUILD_RENDER_VIZ` | ON | `ergo_render_viz`。`pictor` ターゲットがあれば `ergo_render_viz_pictor` (C++20) と CLI `ergo_render_viz` も | `TELA_GRAPH` | スキップ (STATUS) |
| `ERGO_BUILD_GRAPH_LAYOUT` | ON | `ergo_graph_layout` | `TELA_GRAPH` | スキップ (STATUS) |
| `ERGO_BUILD_PACKAGE_MODEL` | ON | `ergo_package_model` | — | — |
| `ERGO_BUILD_PACKAGE_SCAN` | ON | `ergo_package_scan` | — | — |
| `ERGO_BUILD_PACKAGE_VIZ` | ON | `ergo_package_viz`、CLI `ergo_package_viz`、ターゲット `ergo_package_graphs` | `PACKAGE_MODEL` + `PACKAGE_SCAN` + `GRAPH_LAYOUT` | スキップ (STATUS) |
| `ERGO_BUILD_PACKAGE_MANAGER` | ON | `ergo_package_manager` | — | — |
| `ERGO_BUILD_PACKAGE_WATCH` | ON | `ergo_package_watch` (`ergo_pkg outdated` / `watch` もこれで有効になる) | `PACKAGE_MANAGER` | スキップ (STATUS) |
| `ERGO_BUILD_SHURIKEN_MIGRATOR` | ON | `ergo_shuriken_migrator` と CLI (legacy。一覧に載せない理由は `module_list.md`) | `PARTICLE` + `GPU_PARTICLE` | スキップ (STATUS) |
| `ERGO_BUILD_HTTP` | **OFF** | `ergo_http`。ON にすると `ERGO_WITH_CURL` を強制する (取得対象の libcurl を伴うため既定 OFF) | 管理対象の libcurl (`CURL::libcurl`) | 構成エラー (取得が許されない・取得できないとき) |
| `ERGO_BUILD_HOT_RELOAD` | **OFF** | `ergo_hot_reload` と `ergo_add_hot_module()` (`cmake/ErgoHotModule.cmake`)。テスト ON なら `test_hot_reload_*` と試験用のホットモジュール `ergo_hot_fixture_*`。実行時に共有ライブラリを読む開発用の機能なので既定 OFF ([hot_reload.md](../module/hot_reload.md)) | — | — |
| `ERGO_BUILD_LIVE_REVIEW` | **OFF** (`mechanics` では ON) | `ergo_live_review` (core・C の橋)。`ergo_http` があるときは `ergo_live_review_http` も。Tela があれば `_ui` / `_surface`、`ergo_input` があれば `_input`、`ergo_ui_kit` があれば `_ui_kit`、`ergo_tela_layer` と glslc (Vulkan SDK) があれば `_overlay` (Pictor の `ui_widget` シェーダーをビルド時に `<build>/live_review/shaders/` へ作る)。テスト ON なら `test_live_review_*`。開発用の機能なので既定 OFF ([live_review.md](../feature/module/live_review.md)) | `WORLD_TIME`・`IO` | 構成エラー |
| `ERGO_BUILD_SCENARIO` | **OFF** | `ergo_scenario`。テスト ON なら `test_scenario_*` (必須の回帰テスト `LandingSync_OneTickShift_AudioVisualScore` を含む)、試験用の着地ゲーム `scenario_landing_fixture` と記録済みシナリオを書き直す `scenario_landing_record`。試遊の記録と再生検証は開発用の機能なので既定 OFF ([scenario.md](../module/scenario.md)) | — | — |
| `ERGO_BUILD_STUDIO` | ON | Ergo Studio のライブラリ (`ergo_studio_net` / `_host` / `_platform` / `_plugins` / `_ui`) とテスト。exe `ergo_studio` (`build/studio/`) は Pictor (`ERGO_PACKAGES=pictor`) と Vulkan SDK が揃ったときだけウィンドウ付き、無ければヘッドレスで作る ([ergo.md](../feature/tool/ergo.md)) | — (ウィンドウには Pictor + Vulkan) | ウィンドウ無しの exe になる (STATUS) |
| **付随ターゲット** | | | | |
| `ERGO_BUILD_PARTICLE_LINK` | ON | `ergo_particle_link` (`particle` プラグインから設定を受け取る受信専用の WS フィーダー) と `test_editor_link` | `PARTICLE` | 宣言されない |
| `ERGO_BUILD_SCENE_LINK` | ON | `ergo_scene_link` (`scene_editor` プラグインのエンジン側クライアント) と `test_scene_editor_link` | `SCENE` | 宣言されない |
| `ERGO_BUILD_SITUATION_STAGE` | ON | `ergo_situation_stage` (再現レシピから世界をその場面にする `StageDirector` と標準の役) と `test_situation_stage_plan` / `test_situation_stage_director` | `SITUATION` + `SCENE` + `CAST` + `BLACKBOARD` + `RESOURCE` | スキップ (STATUS) |
| `ERGO_BUILD_SITUATION_LINK` | ON | `ergo_situation_link` (`situation` プラグインのゲーム側クライアント) と `test_situation_link`。ON のとき `ergo_situation` に `ERGO_SITUATION_DEV` が付き、ピン留め・試し・事実の上書き・再現が効く。**配るビルドは OFF にする** (これらは何もしなくなる) | `SITUATION` + `SITUATION_STAGE` | 宣言されない (`SITUATION_STAGE` が無いときは STATUS) |
| `ERGO_BUILD_SITUATION_TRACE` | ON | `ergo_situation_trace` (遊んだ記録の書き手と読み手、[situation_observe.md](../feature/module/situation_observe.md)) と `test_situation_trace`。書き手は `ERGO_SITUATION_DEV` が付くビルド (`SITUATION_LINK=ON`) でだけ書く。配るビルドでは何も作らない | `SITUATION` | 宣言されない |
| `ERGO_BUILD_SITUATION_OBSERVE` | ON | `ergo_situation_observe` (記録と観察カードから区間・条件の候補・下書きを出す開発用の部品。ゲームには入れない) とコマンド `ergo_situation_cli`、`test_situation_observation` / `_segment` / `_condition_candidates` / `_drafts` / `_analysis`、`situation_cli_check` | `SITUATION` + `SITUATION_TRACE` | スキップ (STATUS) |
| `ERGO_BUILD_LOG_LIVE` | ON | `ergo_log_live` (`LiveSink`: `ergo_log` の行を `log` プラグインへ WS で送る) と `test_live_sink` | `LOG` | 宣言されない |
| `ERGO_BUILD_PACKAGE_CLI` | ON | CLI `ergo_pkg` (ターゲット `ergo_pkg_cli`): `init` / `list` / `doctor` / `fetch` / `add` / `remove` / `update` / `status`。`outdated` / `watch` は `PACKAGE_WATCH`、Revisor / Concordia の読み手は `HTTP` があるときだけ | `PACKAGE_MANAGER` | スキップ (STATUS) |
| **モジュール固有ノブ** | | | | |
| `ERGO_AUDIO_BACKEND` | `auto` | `ergo_audio` のバックエンド: `auto` (FMOD を探し、無ければ dummy) / `fmod` (SDK 必須) / `dummy` (no-op 強制) / `sonus` (LUDIARS Sonus、`ERGO_SONUS_DIR` 必須。`auto` は選ばない) / `miniaudio` (固定した版を取得、SDK 不要。`auto` は選ばない)。FMOD の場所は `FMOD_SDK_DIR`。Sonus 版は [../module/audio_sonus.md](../module/audio_sonus.md) | `AUDIO` | `fmod` で SDK が無ければ構成エラー、`miniaudio` で取得できなければ構成エラー、`auto` は dummy (STATUS)。他の値は構成エラー |
| `ERGO_SONUS_DIR` | (空) | Sonus のソースのチェックアウト。`add_subdirectory` で読む (同梱・取得はしない、`cmake/ErgoSonus.cmake`) | `ERGO_AUDIO_BACKEND=sonus` か `ERGO_WITH_SONUS` のときだけ使う。CMake 3.24 以上、gcc / clang / MinGW / MSVC | 空・Sonus でない・CMake が古い・MSVC (cl / clang-cl) で Windows (MSVC) 対応の無い Sonus は構成エラー |
| `ERGO_AUDIO_WEB_PTHREAD_POOL_SIZE` | `8` | Emscripten (ブラウザ) のとき、`ergo_audio` (Sonus) が実行ファイルに付ける `-sPTHREAD_POOL_SIZE`。Sonus のスレッド (音声 + リアルタイム 2 + 通常 2 + IO) は `snd_create()` の中で作られ、ページのメインスレッドは新しい worker の起動を待てないので、`main()` の前に用意しておく。`0` = ホストが自分で付ける | Emscripten のときだけ使う (`-pthread` も付く) | 数でない値はリンクエラー |
| `ERGO_WITH_SONUS` | OFF | `ergo_audio` が別のバックエンドでも Sonus を取り込む (Studio の `sonus` プラグインだけ欲しいとき)。Sonus を取り込んだ構成で `ERGO_BUILD_STUDIO` なら `sonus` プラグイン ([../feature/tool/sonus.md](../feature/tool/sonus.md)) とそのテストを作る | `ERGO_SONUS_DIR` | 上と同じ |
| `ERGO_PARTICLE_HAS_RENDERER` | OFF | `ergo_particle` の Vulkan ビルボード描画 (`ERGO_PARTICLE_HAS_RENDERER=1`) | `PARTICLE`、`pictor` ターゲット + Vulkan SDK | Vulkan が無ければ STATUS (`renderer requested but Vulkan not found`)。`pictor` が無ければ何も出さずに描画なし |
| `ERGO_GPU_PARTICLE_COMPILE_SHADERS` | ON | `ergo_gpu_particle` の compute シェーダを `glslc` で SPIR-V に bake | `GPU_PARTICLE`、`glslc` | スキップ (STATUS `glslc not found — SPIR-V bake skipped`) |
| `ERGO_RENDER_REQUIRE_REAL` | OFF | 実描画経路 (`pictor` + Vulkan) を確保できないデスクトップ構成を構成エラーにする | `RENDER` | OFF のデスクトップは WARNING (`Vulkan-free build only`)。Android / iOS はこのノブに関係なく構成エラー |
| **管理対象の外部ライブラリ** ([third-party-deps.md](third-party-deps.md)) | | | | |
| `ERGO_FETCH_DEPENDENCIES` | ON | 依存を upstream から取得してよいかのマスタースイッチ (`cmake/ErgoDependencies.cmake`) | — | OFF で override も無いまま要求されると構成エラー |
| `ERGO_WITH_CURL` | OFF | libcurl を取得してビルド (`CURL::libcurl`、`third_party/dependencies.cmake`) | `ERGO_FETCH_DEPENDENCIES` か `ERGO_SOURCE_DIR_CURL` | 構成エラー |
| `ERGO_ODEUM_SOURCE_DIR` | (空) | Odeum の checkout。`native/` を取り込み、`play` プラグインの遠隔プレイ (映像・入力) を Odeum の `odeum_remote_play` で持つ ([play.md](../feature/tool/play.md)) | Odeum の依存 (libdatachannel・Boost・nlohmann_json・Lorica・OpenSSL 3。Odeum の CMake が取得、オフラインは `FETCHCONTENT_SOURCE_DIR_*`) | 空なら遠隔プレイなし (ビルド・実行・ログだけ) |
| `ERGO_TELA_SOURCE_DIR` | (空) | Tela の checkout。`add_subdirectory` で取り込み、Studio の UI を Tela で描く: ブラウザの `/shell/` と、Pictor + Vulkan があれば窓の GPU 描画 (`Tela::Gpu`) ([shell.md](../feature/tool/shell.md))。Tela のヘッダーを読むターゲットだけ C++20 | 窓の GPU 描画は `ERGO_PACKAGES=pictor` と Vulkan SDK | 空なら今までの ui_kit の窓だけ (`/shell/` なし) |
| `ERGO_PORTUS_SOURCE_DIR` | (空) | Portus の checkout の `cpp/` フォルダ。Ergo Studio の Web サーバ (ルート表・手元と遠隔の口) を Portus C++ で持つ (`cmake/ErgoStudioPortus.cmake`、[ergo.md](../feature/tool/ergo.md)) | Portus の依存 (Lorica (`CMAKE_PREFIX_PATH`)・OpenSSL 3) | 空なら Web サーバと `ergo_studio` の実行ファイルを作らない (HTTP を使わないライブラリとテストは作る)。古い `src/studio/net` のサーバへは戻らない |
| `ERGO_STUDIO_REQUIRE_WEB` | OFF | ON: Portus (Studio の Web サーバ) が使えないときに構成エラーにする (アプリを必ず作るビルド用) | — | OFF なら Web サーバなしで構成を続ける (STATUS) |
| `ERGO_BUILD_THIRDPARTY_SMOKE` | OFF | 疎通テスト `test_thirdparty_deps` (curl を強制 ON) | `ERGO_BUILD_TESTS` | テストを作らない (curl は ON のまま取得・ビルドする) |
| `ERGO_CURL_USE_SSL` | ON | curl の TLS backend を有効化 (Windows は Schannel、`cmake/deps/curl.cmake`) | `ERGO_WITH_CURL` | 宣言されない |
| `ERGO_DEPENDENCY_CACHE_DIR` | (空) | 取得ソースの共有キャッシュ dir (空 = `<build>/_deps`) | — | — |
| `ERGO_SOURCE_DIR_<UPPER>` | (空) | その依存を取得せずローカルソースで差し替える (オフライン用、例 `ERGO_SOURCE_DIR_CURL`) | — | — |
| **Lorica の守り** ([hardening.md](hardening.md)、`cmake/ErgoHardening.cmake`) | | | | |
| `ERGO_HARDENING` | `auto` | Ergo の全ターゲットに Lorica (境界の部品・baseline の守り・危険な C 関数の拒否) を入れる。`auto` は Lorica が対応しないツールチェイン (macOS / iOS / Android / Emscripten / MinGW、CMake 3.24 未満) で WARNING を出して守り無しでビルド、`required` はそこで構成エラー | Windows の MSVC 系か Linux の GCC / Clang、CMake 3.24 以上 | `auto` は WARNING (`built WITHOUT Lorica hardening`)、`required` は構成エラー |
| `ERGO_HARDENING_PROFILE` | `auto` | ネットワークの受け口のターゲット (`ergo_hardening_mark_network`) の段階: `auto` (使えれば EXTENDED、無理なら理由を STATUS)・`extended` (必須)・`baseline` | `ERGO_HARDENING` が有効 | `extended` で使えなければ構成エラー |
| `ERGO_BUILD_FUZZERS` | OFF | パーサの libFuzzer の入口 `fuzz_<name>` を作る (`cmake/ErgoFuzz.cmake`)。同じ入口の固定入力の回帰 `fuzz_regress_<name>` は `ERGO_BUILD_TESTS` で常に作り ctest に入る | Clang、ASan の構成 (`CMAKE_CXX_FLAGS` / `CMAKE_EXE_LINKER_FLAGS` に `-fsanitize=address`) | 構成エラー |
| `LORICA_SOURCE_DIR` | (空、環境変数 `LORICA_SOURCE_DIR` があればその値) | Lorica のローカルのチェックアウト。空なら `ERGO_SOURCE_DIR_LORICA`、それも空なら固定 commit を取得 | — | Lorica でないディレクトリは構成エラー |
| **LUDIARS パッケージ・ハブ** ([packages.md](packages.md) の「変数」) | | | | |
| `ERGO_PACKAGES` | (空) | 使う link パッケージの列 (`pictor;tela`)。空ならホストの宣言の `host.use`、それも無ければ互換モード M0 | — | — |
| `ERGO_PACKAGES_OPTIONAL` | (空) | 選んだうち、どの経路でも見つからなければ使わないもの (空なら `host.optional`) | — | — |
| `ERGO_PACKAGES_STRICT` | OFF | 警告扱いの検査結果を構成エラーにする (CI・出荷構成) | — | — |
| `ERGO_PACKAGES_FETCH` | OFF | 選んだパッケージを pin の SHA で取得してよい (ネットワーク) | — | — |
| `ERGO_PACKAGES_SIBLING_ROOT` | (空) | 兄弟チェックアウト `<root>/<Repo>` の探索を明示的に許す (P3 の使用関係図・`ergo_pkg watch` の取得元にも使う) | — | — |
| `ERGO_PACKAGE_MANIFEST_EXTRA` | (空) | ホストの宣言 (または旧来の追加マニフェスト) の場所。空ならホスト直下の `ergo-packages.json` が `host` 節を持つときそれ | — | — |
| `ERGO_PACKAGES_HOST_ID` | (空) | resolved.json の `host.id` (`host.code` が無いときだけ。空なら `CMAKE_PROJECT_NAME`) | — | — |
| `ERGO_PACKAGE_FEATURES_<NAME>` | (空) | 機能の足し引き (`+web;-vulkan`。空なら `host.features.<name>`) | — | — |
| `ERGO_PACKAGE_REV_<NAME>` | (空) | pin の一時上書き (検証用、PKG-06) | — | — |
| `ERGO_PACKAGE_SOURCE_DIR_<NAME>` | (空) | ローカルソースを明示 (worktree・オフライン) | — | — |
| `ERGO_PACKAGE_PROVIDED_<NAME>` | (空) | ホストが自分で作ると明示 (照合は行う) | — | — |
| **ホストのブートストラップ** (`ergo_pkg init` が書く `cmake/ergo-bootstrap.cmake`、ひな形は `cmake/packages/ergo-bootstrap.cmake.in`) | | | | |
| `ERGO_SOURCE_DIR` | (空) | ホストが取り込む Ergo のチェックアウト。空なら兄弟 `<host>/../<Repo>`、次に `ERGO_BOOTSTRAP_FETCH` | — | 指したディレクトリが Ergo でなければ構成エラー |
| `ERGO_BOOTSTRAP_FETCH` | OFF | チェックアウトが見つからないとき `host.ergo.rev` の Ergo を取得する (ネットワーク、全履歴) | — | 見つからず OFF なら構成エラー |

`<UPPER>` / `<NAME>` は依存名・パッケージ名を大文字にし `-` を `_` にしたもの
(`curl` → `CURL`、`pictor` → `PICTOR`)。

Ergo の中では `BUILD_SHARED_LIBS` を無視し、モジュールは常に STATIC
(`ergo: module libraries are always STATIC; BUILD_SHARED_LIBS ignored`)。ホスト自身の
`BUILD_SHARED_LIBS` / `BUILD_TESTING` は書き換えない。

### ビルド時に定義されるマクロ (フラグではなく自動分岐)

| マクロ | 条件 |
|---|---|
| `ERGO_RENDER_HAS_VULKAN=1` | `pictor` が `PICTOR_HAS_VULKAN` を公開し、`ErgoRenderBackend.cmake` が対象 platform の実描画経路を解決したとき |
| `ERGO_RENDER_PLATFORM_DESKTOP=1` / `ANDROID=1` / `IOS=1` | `ErgoRenderBackend.cmake` が解決した platform に対応する 1 つを定義 |
| `ERGO_AUDIO_BACKEND_FMOD=1` / `ERGO_AUDIO_BACKEND_DUMMY=1` / `ERGO_AUDIO_BACKEND_SONUS=1` / `ERGO_AUDIO_BACKEND_MINIAUDIO=1` | `ergo_audio` が実際に選んだバックエンド (`SONUS` のときだけ `ergo/audio/sonus_options.h` の関数がある) |
| `ERGO_STUDIO_HAS_SONUS=1` | `ergo_studio` に `sonus` プラグインが入ったとき (Sonus を取り込み、`ergo_studio_ui` があるとき) |
| `ERGO_TELA_GRAPH_HAS_TELA=1` / `ERGO_RENDER_VIZ_HAS_PICTOR=1` | `ergo_tela_graph_tela` / `ergo_render_viz_pictor` が作られたとき |

CMake の必須要件: バージョン `>= 3.20` (`cmake_minimum_required`)、C++17
(`ergo_math` / `ergo_physics2d` と上の C++20 アダプタは C++20)、`Threads`
(`find_package(Threads REQUIRED)`)。

### 構成時に読む環境変数

| 変数 | 読むもの | 役割 |
|---|---|---|
| `FMOD_SDK_DIR` | `cmake/FindFMOD.cmake` | FMOD Core SDK の場所 (同名のキャッシュ変数でもよい) |
| `LORICA_SOURCE_DIR` | `cmake/ErgoHardening.cmake` | キャッシュに `LORICA_SOURCE_DIR` が無い初回の構成で、その既定値にする (入れ子の構成をするテストに外側のビルドの Lorica を渡す) |
| `LOCALAPPDATA` (Windows) / `XDG_STATE_HOME` / `HOME` | `cmake/packages/ErgoPackageWatchNotice.cmake` | `ergo_pkg watch` の状態ディレクトリ (`.../ergo/pkg-watch`) を探して、構成ログに更新の知らせを出す |

## CMake プリセット

`CMakePresets.json`。`binaryDir` はすべて `build/<プリセット名>`。

| プリセット | 種類 | 内容 | 詳細 |
|---|---|---|---|
| `vs2022` / `vs2022-deps` | configure + build (`-debug` / `-release`) | Visual Studio 2022。テスト・dummy・ベンチ OFF、audio は dummy。`-deps` は `ERGO_WITH_CURL` + `ERGO_BUILD_HTTP` | [ide-projects.md](ide-projects.md) |
| `xcode` / `xcode-deps` | configure + build (`-debug` / `-release`) | Xcode。内容は vs2022 系と同じ (`-deps` は OpenSSL の curl) | [ide-projects.md](ide-projects.md) |
| `ci-linux-gcc` | configure + build + test | Ninja、Release、`g++`、テスト ON、audio は dummy (Linux のみ) | [ci.md](ci.md) |
| `ci-linux-clang` | configure + build + test | Ninja、Release、`clang++`、`-Wall -Wextra` | [ci.md](ci.md) |
| `ci-asan` | configure + build + test | Ninja、Debug、ASan + UBSan。test プリセットが `ASAN_OPTIONS=detect_leaks=1` / `UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1` を設定 | [ci.md](ci.md) |
| `ci-tsan` | configure + build + test | Ninja、Debug、`clang++`、ThreadSanitizer (手元で回す) | [hardening.md](hardening.md) |
| `fuzz-clang` | configure + build | Ninja、RelWithDebInfo、`clang++`、ASan + UBSan、`ERGO_BUILD_FUZZERS=ON` (`fuzz_<name>` を手で回す) | [hardening.md](hardening.md) |
| `mechanics-clang-cl` | configure + build + test | Ninja、Release、`clang-cl` + `lld-link`、`ERGO_MODULE_SET=mechanics`、`ERGO_PACKAGES` 空、テスト ON (Windows のみ。`vcvars64.bat` の環境で実行) | [module-sets.md](module-sets.md) |
| `mechanics-clang` | configure + build + test | Ninja、Release、`clang++` + libc++ / compiler-rt / libunwind / lld、`-Wall -Wextra`、`ERGO_MODULE_SET=mechanics`、`ERGO_PACKAGES` 空、テスト ON (Linux のみ) | [module-sets.md](module-sets.md) |
| `ci-packages` | configure + build (Release) + test | `ERGO_PACKAGES=pictor;tela` + `ERGO_PACKAGES_FETCH` + `ERGO_PACKAGES_STRICT`、テスト ON、audio は dummy (ネットワークが要る。`packages-integration.yml` が使う) | [ci.md](ci.md) / [packages.md](packages.md) |

`ci-linux-*` / `ci-asan` / `ci-tsan` / `fuzz-clang` は隠しプリセット `ci-base` (Ninja、`ERGO_BUILD_TESTS=ON`、
`ERGO_AUDIO_BACKEND=dummy`) を継承する。`mechanics-*` は隠しプリセット `mechanics-base` (Ninja、Release、
`ERGO_MODULE_SET=mechanics`、`ERGO_PACKAGES` 空、`ERGO_BUILD_TESTS=ON`) を継承する。

## 環境変数 (ergo_studio)

`ergo_studio.exe` が読む変数の全部。読むのは `tools/studio/studio_settings.cpp` と
`tools/studio/plugins/studio/studio_config.cpp` の 2 か所だけで、プラグインは環境変数を
自分で読まない。**秘密情報は `ERGO_ACTIO_TOKEN` / `ERGO_CURARE_TOKEN`** で、
シェル (か Excubitor) の環境変数として渡し、ファイルに書いてコミットしない。
`musa_melpomene` の GitHub トークンは環境変数ではなく OS の資格情報ストアに置く。

| 変数 | 既定 | 読むもの | 役割 | 出典 |
|---|---|---|---|---|
| `PORT` | `5170` | サーバ全体 | listen ポート (1..65535。それ以外は起動しない) | `tools/studio/studio_settings.cpp` |
| `ERGO_HOST` | `127.0.0.1` | サーバ全体 | bind するアドレス。LAN に出したいときだけ `0.0.0.0` などにする。この名前は `Host` 検査でも信頼される | `tools/studio/studio_settings.cpp` |
| `ERGO_STUDIO_PUBLIC_HOSTS` | (なし) | サーバ全体 | Cloudflare Access 経由で公開する名前 (カンマ区切り、ポートなし)。この名前の要求は `Cf-Access-Jwt-Assertion` ヘッダーがあるときだけ通す。listen は loopback のまま ([web.md](../feature/tool/web.md)) | `tools/studio/studio_settings.cpp` |
| `ERGO_STUDIO_FFMPEG` | `ffmpeg` (PATH) | `play` | 遠隔プレイで窓を撮る ffmpeg ([play.md](../feature/tool/play.md)) | `tools/studio/plugins/play/play_plugin.cpp` |
| `ERGO_STUDIO_STUN_URLS` | `stun:stun.cloudflare.com:3478` | `play` | STUN サーバー (カンマ区切り、`stun:` / `stuns:` だけ) | `tools/studio/plugins/play/play_plugin.cpp` |
| `ERGO_STUDIO_TURN_KEY_ID` / `ERGO_STUDIO_TURN_KEY_API_TOKEN` | (なし) | `play` | Cloudflare TURN の鍵。両方あるときだけ TURN を使う。片方だけなら起動エラー。値はログにも API にも出さない | `tools/studio/plugins/play/play_plugin.cpp` |
| `ERGO_PLUGIN_DIR` | (なし) | 外部プラグインの読み込み | ゲーム固有の plugin pack のディレクトリ。OS のパス区切りで複数可 ([external-plugins.md](external-plugins.md))。`studio` の台帳で有効な pack が後ろに足される | `tools/studio/studio_settings.cpp` / `tools/studio/main.cpp` |
| `ERGO_PICTOR_PROFILE_DIR` | (なし。未設定なら API は 503) | `render_pipeline` | `*.profile.json` の場所 ([plugin-data-roots.md](plugin-data-roots.md)) | `tools/studio/studio_settings.cpp` |
| `VISUS_PROJECT_ROOTS` | (なし。未設定なら API は 503) | `visus` | 描画定義のプロジェクトルート。`;` 区切りで複数可 | `tools/studio/studio_settings.cpp` |
| `ERGO_UI_LAYOUT_ROOT` | (なし。未設定ならファイル API は 503) | `ui_layout` | `*.uilayout.json` を読み書きしてよいルート | `tools/studio/studio_settings.cpp` |
| `ERGO_VFX_BACKEND` | `cli` | `vfx-suggest` / `vfx-breed` | LLM の呼び方。`cli` (Claude CLI) だけ。それ以外はヘルスが `ok:false` で生成は失敗する | `tools/studio/studio_settings.cpp` |
| `ERGO_VFX_MODEL` | `haiku` | `vfx-suggest` / `vfx-breed` | 使うモデル | `tools/studio/studio_settings.cpp` |
| `CLAUDE_BIN` | `claude` | `vfx-suggest` / `vfx-breed` | Claude CLI の実行ファイル | `tools/studio/studio_settings.cpp` |
| `ERGO_STUDIO_FONT` | `<WINDIR>\Fonts\meiryo.ttc` | ウィンドウ | UI の文字に使うフォント (TrueType の glyf/loca 輪郭が要る) | `tools/studio/studio_settings.cpp` |
| `USERPROFILE` (Windows) / `HOME` | — | `studio` / `musa_*` | ホームディレクトリ (`.ergo-studio`、`.ars/{melpomene,terpsichore,spec}` の親) | `tools/studio/studio_settings.cpp` |
| `ERGO_STUDIO_HOME` | `<home>/.ergo-studio` | `studio` | 台帳・取得したプラグインの置き場 | `tools/studio/plugins/studio/studio_config.cpp` |
| `LUDIARS_ROOT` | (なし) | `studio` | catalog と Revisor CLI の場所 (Excubitor が注入する) | 同上 |
| `EXCUBITOR_URL` | catalog から | `studio` | Excubitor の URL (Excubitor が注入する) | 同上 |
| `ERGO_ACTIO_TOKEN` | (なし = local mode) | `studio` | **秘密情報**。Actio の Cernere Bearer トークン | 同上 |
| `ERGO_CURARE_URL` | topology の `CURARE_URL` | `studio` | 遠隔の Cu Server | 同上 |
| `ERGO_CURARE_TOKEN` | (なし) | `studio` | **秘密情報**。Curare の Cernere Bearer トークン | 同上 |
| `ERGO_PLUGIN_OWNERS` | `LUDIARS` | `studio` | プラグイン取得を許す GitHub owner (カンマ区切り) | 同上 |
| `ERGO_STUDIO_TIMEOUT_MS` | `8000` | `studio` | サービス呼び出し 1 回の上限 | 同上 |
| `ERGO_STUDIO_TEST_FONT` | (なし。未設定ならスキップ) | テスト `test_studio_shell_text` | テストで使うフォント | `tests/studio/test_studio_shell_text.cpp` |

コマンドライン: `--headless` でウィンドウを開かずサーバだけ動かす。

LLM が無い・失敗したときも `vfx-suggest` / `vfx-breed` 以外のプラグインは影響を受けず、
`vfx-breed` の進化は方向指示なしで動く。

## 環境変数 (`ergo_pkg`)

`ergo_pkg` (CLI) が実行時に読む変数。コマンドラインの引数があればそちらが優先する。
パッケージ・ハブの構成時の変数 (`ERGO_PACKAGES` ほか) は上の表と
[packages.md](packages.md) の「変数」を参照。

| 変数 | 使うコマンド | 優先順位と役割 | 出典 |
|---|---|---|---|
| `ERGO_PKG_CACHE_DIR` | `outdated` / `watch` | 既存のツリーレス bare ミラー `<cache>/mirrors/<Repo>.git` を探す場所 (作らない)。`--cache` > `ERGO_PKG_CACHE_DIR` > `ERGO_DEPENDENCY_CACHE_DIR`。どれも無ければミラーを使わず、遅れの距離 (commit 数) は出ない | `tools/package_cli/watch_paths.cpp:39` / `tools/package_cli/git_remote_source.cpp:39` |
| `ERGO_PKG_CACHE_DIR` | `update` / `add` (`--rev` がタグ / ブランチ名のとき) | 版を解決するミラーの置き場 (無ければ作る)。`--cache` > `ERGO_PKG_CACHE_DIR` > `ERGO_DEPENDENCY_CACHE_DIR` > 一時ディレクトリの `ergo_pkg` | `tools/package_cli/git_rev_resolver.cpp:41-48` / `tools/package_cli/edit_support.cpp:15` |
| `ERGO_DEPENDENCY_CACHE_DIR` | `fetch` (と上のミラー) | 取得先。`--cache` > `--build` の `FETCHCONTENT_BASE_DIR` (無ければ `<build>/_deps`) > `ERGO_DEPENDENCY_CACHE_DIR` | `tools/package_cli/cmd_fetch.cpp:55` |
| `ERGO_SOURCE_DIR` | 全コマンド | 使う Ergo のチェックアウト。`--ergo` > `ERGO_SOURCE_DIR` > `ergo_pkg` をビルドした Ergo | `tools/package_cli/host_context.cpp:42` |
| `ERGO_PACKAGES_SIBLING_ROOT` | `outdated` / `watch` | 兄弟チェックアウト `<root>/<Repo>` を取得元にする。`--root` > `ERGO_PACKAGES_SIBLING_ROOT` | `tools/package_cli/watch_paths.cpp:43` |
| `ERGO_WATCH_REVISOR_URL` / `ERGO_WATCH_CONCORDIA_URL` | `watch` | Revisor / Concordia の URL (loopback だけ受け付ける)。`--revisor-url` / `--concordia-url` が優先。`-DERGO_BUILD_HTTP=ON` で作った `ergo_pkg` だけが読む | `tools/package_cli/provenance_endpoints.cpp:31-32` |
| `LOCALAPPDATA` (Windows) / `XDG_STATE_HOME` / `HOME` | `watch` | 状態ディレクトリ (`.../ergo/pkg-watch`)。`--state` が優先 | `tools/package_cli/watch_paths.cpp:30-33` |

一時ディレクトリに作られたミラーは `outdated` / `watch` からは見えないので、遅れの距離を
出すなら `--cache` か `ERGO_PKG_CACHE_DIR` を両方のコマンドで揃える。

`ERGO_BOOTSTRAP_FETCH` と、ホストのブートストラップの `ERGO_SOURCE_DIR` は環境変数では
なくホストの CMake キャッシュ変数 (上の表の「ホストのブートストラップ」)。

## ポート

| ポート | 用途 | 上書き |
|---|---|---|
| `5170` | `ergo_studio` の全プラグイン (HTTP / WS)。エンジン側のクライアント (`ergo_bind` / `ergo_particle_link` / `ergo_scene_link` / `ergo_log_live`) も既定でここへつなぐ | `PORT` 環境変数 (クライアント側は各 `connect` の引数) |

> 旧 `particle-editor` (5173) / `variable-editor` (5174) は廃止済みで、すべて
> 5170 に統合 ([`../feature/tool/ergo.md`](../feature/tool/ergo.md) 「互換性」)。

## 関連ガイド

- C++ ビルド: [build-cpp.md](build-cpp.md)
- ツール起動: [run-tools-ergo.md](run-tools-ergo.md)
- 外部プラグイン: [external-plugins.md](external-plugins.md)
- プラグイン資産ルート: [plugin-data-roots.md](plugin-data-roots.md)
- CI と手元での再現: [ci.md](ci.md)
- ブランチ + PR 運用: [branch-and-pr.md](branch-and-pr.md)
