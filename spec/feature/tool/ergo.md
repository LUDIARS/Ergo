# ergo (unified developer tool) 仕様

## 概要

Ergo の開発者向けツール (particle / variable / scene_editor / log / Studio など) を
**1 つの C++ ネイティブアプリ `ergo_studio.exe` + プラグインアーキテクチャ** に
統合したもの。ソースは `tools/studio/` (exe とプラグイン) と `src/studio/` +
`include/ergo/studio/` (ライブラリ)、テストは `tests/studio/`。

旧版 (`tools/ergo/`、Node + Hono + Electron + TypeScript) は 2026-11-06 に削除した。
ネイティブ化の設計判断は [2026-11-05-ergo-studio-native.md](../../plan/2026-11-05-ergo-studio-native.md)。

統合した理由 (旧ツール群からの経緯):

- ツールごとにビルド設定を保守するのが冗長
- ポートが増え続けるのが開発者側のノイズ (5173, 5174, ...)
- 複数エディタを 1 画面で横断的に使いたいケースがある (ビルド設定を
  切り替えずに WebSocket 経由でリアルタイム編集を並行する)

## 運用方針

- **1 プロセス / 1 ポート / 複数プラグイン**
- `ergo_studio` は **共有プラグインホスト**。ホスト + 汎用プラグインだけを持ち、
  ゲーム固有のエディタは持たない
- 各プラグインは自身の HTTP ルートと WS ハンドラを提供する
- プラグインの 2 系統:
  - **組み込み (汎用)** — `tools/studio/plugins/<dir>/` に配置し
    `tools/studio/builtin_plugins.cpp` に登録した、どのホストプロジェクトでも使うもの。
    実在する組み込みプラグインの正本は `builtin_plugins.cpp` で、一覧は下の
    「プラグイン一覧」 (ctest `test_module_catalog` が両者の一致を検査する)
  - **外部 (ゲーム固有)** — ホストリポ側の plugin pack (C ABI の共有ライブラリ) に置き、
    `ERGO_PLUGIN_DIR` 環境変数で指定したディレクトリから起動時に読み込む
    (`src/studio/host/external_loader.cpp`)。Ergo を fork せずに各ゲームが自分の
    エディタを足せる
- 新しいツールは **新規プラグインとして追加** (新規サーバは作らない)。
  汎用なら組み込み、特定ゲーム向けなら外部プラグインにする

## 起動モード

- **既定: ウィンドウ付き** (`ergo_studio.exe`)
  - `ERGO_TELA_SOURCE_DIR` あり: タブ UI は 1 つの Tela の宣言で、窓は GLFW + Vulkan のまま
    Tela の GPU バックエンド (`Tela::Gpu`) で描く (`src/studio/tela/`)。同じ UI をブラウザの
    `http://localhost:5170/shell/` でも開ける (画面ごとに配置・フォーカス・スクロール、値は共通)。
    詳細は [shell.md](shell.md)
  - `ERGO_TELA_SOURCE_DIR` なし: GLFW + Vulkan + Pictor の `UIRenderer` / `FrameComposer` で
    ui_kit のタブ UI を描く (`src/studio/shell/`、段 4 で撤去予定)
  - 文字は `ERGO_STUDIO_FONT` (既定 `<Windows>\Fonts\meiryo.ttc`)
  - エンジンクライアント (`ergo_bind` / `ergo_particle_link` / `ergo_scene_link` /
    `ergo_log_live`) は従来通り `ws://127.0.0.1:5170/<id>/ws` に接続する (同じポート)
- 窓はランチャーだけ (下の「ランチャー」)。Web サーバ (下の「Web サーバ」) は窓の「リモート開発サーバ起動」で
  始まり、それまでは何も待ち受けない
- **ヘッドレス: `ergo_studio.exe --headless`**、または Pictor 無し
  (`ERGO_PACKAGES` に pictor が無い) でビルドした exe
  - ウィンドウを開かず、起動直後から Web サーバ。`--project` が無ければプロジェクト未選択のまま
    (`POST /api/launcher/open` かブラウザのランチャーで開く)
- **拠点: `ergo_studio.exe --headless --project <profile.json>`** (Mac / AWS で Excubitor のサービスとして起動する形)
  - 窓を出さず、そのプロフィールを開いて起動直後から Web サーバ。読めないプロフィールは終了コード 1

| 引数 | 内容 |
|---|---|
| `--headless` | 窓を出さない |
| `--project <path>` (`--project=<path>`) | そのワークスペースプロフィールを開いて起動直後から配信する |
| `--remote-port <port>` (`--remote-port=<port>`) | 遠隔の口を `127.0.0.1:<port>` で有効にする (`ERGO_STUDIO_REMOTE_PORT` より優先) |
| `--help` / `-h` | 使い方を出して終わる |

ビルド: `cmake -S . -B build -DERGO_PACKAGES=pictor -DERGO_PACKAGES_FETCH=ON -DERGO_PORTUS_SOURCE_DIR=<Portus>/cpp` →
`cmake --build build --config Release --target ergo_studio` (Vulkan SDK と OpenSSL 3 が要る。
`ERGO_BUILD_STUDIO=OFF` で Studio 一式を外す)。`ERGO_PORTUS_SOURCE_DIR` が無い構成では Web サーバが無いので
`ergo_studio` を作らない (古い `src/studio/net` のサーバには落とさない。`-DERGO_STUDIO_REQUIRE_WEB=ON` で構成エラーにする)。出力は `build/studio/` に
`ergo_studio.exe`・`shaders/`・`sdk/include/ergo/studio/plugin_abi.h`。
起動は Excubitor の `ergo-studio` (`excubitor.catalog.yaml`、`app_kind: native`)。

## ポートと URL

既定ポート: **5170** (`PORT` 環境変数で上書き可)。これは手元の口 (下の「口と入口」)。

| URL                                  | 役割                                            |
|--------------------------------------|------------------------------------------------|
| `http://localhost:5170/api/plugins`  | 登録プラグイン一覧                               |
| `http://localhost:5170/api/health`   | 全プラグイン集約ヘルス                           |
| `http://localhost:5170/<id>/api/*`   | プラグイン固有の REST                            |
| `ws://localhost:5170/<id>/ws`        | プラグイン固有の WebSocket                        |
| `http://localhost:5170/shell/`       | ブラウザで開く Studio の UI (Tela、[shell.md](shell.md)) |
| `ws://localhost:5170/shell/ws`       | そのページの描画と入力 (Tela の WebSession)        |

UI はアプリのウィンドウ (タブ) と、Tela を取り込んだ構成ではブラウザの `/shell/` にある
(同じ宣言)。HTTP / WS はエンジン・ホスト・外部ツールとの接続口として残す。

## Web サーバ (Portus C++)

設計: [2026-11-23-studio-launcher-and-devserver.md](../../plan/2026-11-23-studio-launcher-and-devserver.md) の B と D の 2
(Actio c6c6c340)。開発サーバは別プログラムにせず、Studio 自身が開いたプロジェクトの Web サーバになる (neco 2026-11-24)。
HTTP / WS は Portus C++ (`portus/http.hpp` `ws.hpp` `log.hpp`、`cmake/ErgoStudioPortus.cmake`) の上に作る
(`src/studio/web/`、`ergo_studio_web`)。

- 1 つの Portus のイベントループが両方の口を受ける。HTTP と WebSocket は同じポート (`/<id>/ws`、エンジンの接続口)。
  ハンドラは Portus のスレッドプールで、WebSocket のプラグインのコールバックは接続ごとのスレッドで順に動く
  (どちらもイベントループでは動かさない)。1 接続 1 要求 (`connection: close`)。
- 要求の順序 (`RequestPipeline`): 入口の確認 (403) → ルート表 (表に無い経路は **404**、ハンドラは呼ばない) →
  遠隔の口なら loopback 専用の操作 (403) → ハンドラ (例外は 500)。
- ルート表 (`route_table.h`、Portus の表駆動ルータ): Studio 自身の経路 `GET /api/health` `/api/plugins`
  `/api/launcher/projects`、`/api/launcher/domains`、`/api/launcher/intake`、`POST /api/launcher/open|close|add|remove`、
  `POST /api/launcher/intake/preview|create`、`GET /shell` `/shell/index.html`
  `/shell/tela.js` `/shell/shell.js` と、読み込んだプラグインの `/<id>` 以下。
- 上限: ヘッダー 64 KiB (超えたら 431)、本文 `Content-Length` 32 MiB (超えたら 413、ハンドラの前)、chunked は 411、
  クエリの組は 256 まで、WebSocket の 1 メッセージ 32 MiB (超えたら 1009)、要求を受け切るまで 30 秒。
- ログ: 応答ごとに method・path (クエリは書かない)・status・口・誰か (`who`) を Portus の Logger で書く
  (秘匿名のフィールドは Portus が伏せる。ヘッダーは書かない)。断った要求は warn、遠隔の口は info。
- 起動・停止 (`project::DevServer`): 「リモート開発サーバ起動」でプロジェクトを開いてサーバを始め、「停止」で止めて
  プロジェクトを閉じる。同時に 1 プロジェクト (別のを起動すると今の方を止めてから切り替える)。
  サーバの作り方は外から渡す (`ServeFn`) ので、`ergo_studio_project` はソケットも Portus も知らない。

### 口と入口

cloudflared も `tailscale serve` も 127.0.0.1 から接続してくるので、相手のアドレスでは手元か遠隔かを区別できない。
**どの口で受けたか** (`net::HttpRequest::gate`、サーバが待ち受けから入れる。ヘッダーからは決めない) で操作の範囲を決める。

| 口 | 待ち受け | できること |
|---|---|---|
| 手元 | `127.0.0.1:<PORT>` (既定 5170) | 全操作 |
| 遠隔 | `127.0.0.1:<ERGO_STUDIO_REMOTE_PORT>` (`--remote-port`。**既定は無効**) | 閲覧と、loopback 専用以外の操作。cloudflared / `tailscale serve` の転送先にだけ使う |

入口の確認 (`src/studio/ingress/entrance.cpp`):

- 手元の口: 下の「接続元の制限」のとおり (loopback の名前と同じ Origin)。`ERGO_STUDIO_PUBLIC_HOSTS` /
  `ERGO_STUDIO_TAILNET_HOSTS` の名前の Host が来たら断る (転送先のポートを間違えている)。
- 遠隔の口: Host が
  - `ERGO_STUDIO_PUBLIC_HOSTS` の名前なら Cloudflare Access の `Cf-Access-Jwt-Assertion` が必要。誰か = `Cf-Access-Authenticated-User-Email`
  - `ERGO_STUDIO_TAILNET_HOSTS` (`*.ts.net` だけを読む) の名前なら `tailscale serve` が付ける `Tailscale-User-Login` が必要
    (tailnet の外、Funnel からの要求には無いので断る)。誰か = その値
  - どちらでもない Host (loopback の名前を含む) は断る。Origin があるならその名前と一致すること。
    WebSocket のハンドシェイクも同じ (遠隔では Origin 無しでもヘッダーが要る)。
  - 空のヘッダーは無いものとして扱う。値の中身は見ない (署名の検証は Cloudflare / Tailscale 側)。
- 遠隔の口で断る loopback 専用の操作 (`src/studio/ingress/remote_scope.cpp`、GET / HEAD / OPTIONS 以外):
  `POST /api/launcher/add` `/api/launcher/remove` `/api/launcher/intake/create`、`/studio/*` (AI への指示・プラグインの導入)、`/lesson/*`
  (クラスへの接続)、`/git/*`、`/asset_import/*`、`/tables/*`、`/situation/*`。`mutation_guard` を使うプラグインと `LauncherRoutes` に合わせる。
  ブラウザの `/shell/` は遠隔の口で開いたページを `ScreenAccess::published` にする (Host ではなく口で決める)。
- 公開の設定 (Tunnel の経路と Access、`tailscale serve`) は Studio の外で行う。Studio は自分で変えない。

### 接続元の制限 (クロスサイト / DNS リバインディング)

127.0.0.1 に bind していても、ブラウザは任意のサイトから
`ws://127.0.0.1:5170/...` を開かせ、プリフライト無しの POST (`text/plain` など) も
送らせる。DNS リバインディングのページは自分のホスト名のままここへ届く。そのため
手元の口 (`src/studio/ingress/entrance.cpp` が `src/studio/net/request_guard.cpp` を使う) は次を満たさない要求を **403** で拒む:

- HTTP: `Host` が `localhost` / `*.localhost`、IP リテラル、または `ERGO_HOST` の名前で
  あること。`Origin` があるなら、そのホストが `Host` と一致すること。
  `Origin: null` はクロスサイト扱い
- WebSocket: `Origin` があるなら HTTP と同じ検査。`Origin` 無し (エンジンなどの
  ネイティブクライアント、`ergo_common_ws` は送らない) はどのホスト名で
  つないでもよい (ブラウザは WebSocket のハンドシェイクで必ず `Origin` を送る)

WebSocket の 1 メッセージは最大 **32 MiB**。超えたらその接続を 1009 で閉じる。
`ergo_log_live` の 1 バッチ (512 行 × 8 KiB、全バイトがエスケープされても約 24 MiB) と
シーン JSON はこれに収まる。

## ディレクトリ構造

```
include/ergo/studio/
├── net/        # HTTP / WS の契約 (HttpRequest / IHttpHandler / IWsAcceptor)、request_guard。旧サーバは段 5 で撤去
├── ingress/    # 口ごとの入口の確認、遠隔の口で断る操作 (ソケット無し)
├── web/        # Web サーバ (Portus C++): ルート表、RequestPipeline、WebServer
├── project/    # ランチャーのモデル、/api/launcher/*、DevServer (起動・停止・切り替え)
├── host/       # IPlugin 契約、ローダ、PluginHost (ルーティング)、外部 pack
├── platform/   # WinHTTP クライアント、資格情報ストア、プロセス実行、SHA-256
├── ui/         # StudioApp / ViewBuilder / IPluginView (GPU 非依存)
├── shell/      # フォントアトラス、テキストキャンバス、UiLayer、StudioWindow (Pictor)
└── plugin_abi.h  # 外部 plugin pack の C ABI (v1)
src/studio/{net,ingress,web,project,host,platform,ui,shell}/   # 上の実装 (ergo_studio_<層> ライブラリ)
tools/studio/
├── main.cpp / studio_settings.* / builtin_plugins.*   # exe
└── plugins/    # 組み込み (汎用) プラグイン。1 プラグイン = 1 ディレクトリ
    ├── common/ # プラグイン共通の部品 (JSON・パス検査・ファイル入出力・claude CLI)
    └── <dir>/  # studio / particle / variable / rive / profile / pictor_perf /
                # render_pipeline / visus / ui_layout / vfx_suggest / vfx_breed /
                # scene_editor / log / musa_melpomene / musa_terpsichore / musa_thaleia
tests/studio/   # ctest (mini-gtest)。fake_ws.h / fake_http.h はテスト用の部品
```

ゲーム固有プラグイン (`placer` / `terrain` / `acstage` / `spawn` / `skill`
など) は **このツリーには無い**。各ホストリポの plugin pack に置き、
`ERGO_PLUGIN_DIR` でロードする (後述「外部プラグイン」)。

## Plugin I/F (C++)

`include/ergo/studio/host/plugin.h`。能力ごとにインタフェースを分け (ISP)、
プラグインは持つものだけを返す:

```cpp
class IPlugin {
public:
    virtual const PluginInfo& info() const = 0;    // id / title / description / icon
    virtual IPluginHttp*   http()   { return nullptr; }   // /<id>/*  (接頭辞を外して渡す)
    virtual IPluginSocket* socket() { return nullptr; }   // /<id>/ws
    virtual IPluginHealth* health() { return nullptr; }   // 真偽値 "ok" を持つ JSON
    virtual IPluginView*   view()   { return nullptr; }   // ウィンドウのタブ
};
using PluginFactory = std::function<std::unique_ptr<IPlugin>(const LogFn& log)>;
```

- HTTP / WS のコールバックは接続ごとのスレッドで呼ばれる。状態はプラグインが自分で守る
- `IPluginView` (`include/ergo/studio/ui/plugin_view.h`) は `view_revision()` と
  `build(ViewBuilder&)` だけを持ち、GPU に依存しない (ui_kit のノードを組むだけ)
- プラグインは環境変数を自分で読まない。設定は `tools/studio/studio_settings.cpp` が
  1 か所で読み、`builtin_plugins.cpp` がファクトリに渡す

組み込み (汎用) プラグインの追加は `tools/studio/plugins/<dir>/` を作り、
`builtin_plugins.cpp` にファクトリを 1 行足し、`CMakeLists.txt` の
`ergo_studio_plugins` にソースを足す。

## 外部プラグイン (ゲーム固有)

ゲーム固有のエディタは Ergo リポには置かず、**各ホストリポの plugin pack**
に置く。Ergo を fork せず、各ゲームが自分のエディタを持てるようにするための仕組み。

- 起動時に `ERGO_PLUGIN_DIR` 環境変数 (OS のパス区切りで複数指定可) を読み、
  指定ディレクトリ直下の各サブディレクトリの `ergo_studio_plugin.dll`
  (`.so` / `.dylib`) を読み込んで `ergo_studio_plugin_v1_create` を呼ぶ
  (`src/studio/host/external_loader.cpp`)。契約は C ABI
  `include/ergo/studio/plugin_abi.h` (v1): 文字列は (data, len) の借用、
  応答は `release_response()` まで有効、コールバックは任意のスレッドから並行に呼ばれる
- 壊れた pack エントリはログを出してスキップ — 起動は止めない (下の「プラグイン id と
  読み込みの規則」)。読み込み失敗の OS ダイアログは出さない
- **plugin pack の作り方** (ホストリポ側): `plugin_abi.h` (ビルド出力の
  `build/studio/sdk/include/` にもある) を include した C / C++ の共有ライブラリを
  `<pack>/<id>/ergo_studio_plugin.dll` として置く。例はテストの
  `tests/studio/fixtures/` の echo pack
- **取得した plugin pack**: `studio` プラグインの「プラグイン」画面で GitHub から取得・承認した
  pack は `<studio home>/plugins/ledger.json` (`tools/studio/plugins/studio/plugin_ledger.cpp`)
  に記録され、取得時に CMake でビルドする。有効なものを `ERGO_PLUGIN_DIR` と同じ扱いで
  次回起動時に読み込む。取得元の許可・リビジョン固定・承認は [studio.md](studio.md)。

### プラグイン id と読み込みの規則

組み込み・外部の両方に同じ規則を当てる (`src/studio/host/plugin_loader.cpp`)。

- **id**: `/^[a-z0-9][a-z0-9_-]*$/` に合うこと (URL の 1 セグメントとルートの接頭辞に
  なる)。`api` と `shell` はサーバ自身のルートなので使えない
- **形**: `title` が空でないこと
- **壊れたプラグインの扱い**: 組み込みが壊れていたら起動を止める (このリポのバグ)。
  外部は、ファクトリが例外を投げた・形が違う・id が重複した、のどれでもログを出して
  スキップする。ライブラリが読めない・エントリ関数が無い・ABI 版が違うものもスキップする
- **実行中の失敗**: WS ハンドラが例外を投げたらログを出してその接続だけを 1011 で閉じ、
  サーバは動き続ける。ヘルスの例外も `ok:false` で表示するだけ
- **id の重複**: 先に名乗ったものが勝つ。組み込みが外部より先で、外部は
  `ERGO_PLUGIN_DIR` に並べた順、pack の中ではエントリ名の順
- **`/api/health`**: ファクトリ・形・重複で外したものを
  `rejected: [{id, source, ok:false, err}]` に並べ、そのときは全体の `ok` も false。
  ヘルスが真偽値の `ok` を返さないプラグインは `ok:false` と `err` 付きで表示する

組み込みプラグインを足すときは、`tests/studio/test_studio_plugins.cpp` などで
`GET /<id>/api/health` が 200 で真偽値の `ok` を返すことを検査する。

## プラグイン一覧

`tools/studio/builtin_plugins.cpp` に登録された組み込みプラグインの全部
(29 個)。「供給元」はプラグインにデータを送る側で、次の 4 種類:

- **リポ内クライアント**: Ergo のターゲットがエンジン側から WS で接続する
- **ホスト提供**: ホスト (ゲーム・Pictor を回すプログラム) が自分で送る / 自分で HTTP を出す。Ergo にクライアントは無い
- **ファイル**: 環境変数やホームディレクトリで指したファイル
- **アプリのみ**: サーバは状態を持たない (必要なら LLM を呼ぶだけ)

どのプラグインも `GET /<id>/api/health` を持つ。

<!-- plugin-matrix:begin -->
| id | C++ モジュール | 供給元 | ワイヤ契約と主なエンドポイント | 仕様 |
|---|---|---|---|---|
| `studio` | — | LUDIARS の各サービス (Cc / Actio / Br / Curare / Revisor / Excubitor) を Ergo Studio のプロセスから呼ぶ。接続先は Excubitor catalog | REST `/studio/api/{projects,tasks,runs,templates,sources,resources,plugins,connections,endpoints,status}`。変更系は loopback の Host・同一 Origin・JSON のみ。WS なし | [studio.md](studio.md) |
| `particle` | `ergo_particle` | リポ内クライアント: `ergo_particle_link` (受信のみ、`include/ergo/particle/editor_link.h`) | WS `/particle/ws`: UI が `set` / `replace` を送り、全接続へ `state` を配信。REST `GET` / `POST /particle/api/effect` | 本書「`particle`」、[particle.md](../module/particle.md) |
| `variable` | `ergo_bind` (`ergo_actor` の変数も) | リポ内クライアント: `ergo::bind::Engine::connect` (既定 `127.0.0.1:5170`、`/variable/ws`) | WS `/variable/ws`: `hello` でロール (`engine` / `ui`) を名乗り、登録と値を中継。REST `GET /variable/api/vars`・`/api/actors` | 本書「`variable`」、[bind.md](../module/bind.md) |
| `rive` | — | アプリのみ | WS `/rive/ws`: `publish` (メタ情報) を全接続へ `meta` で配信。REST `GET /rive/api/meta` | [rive.md](rive.md) |
| `profile` | `ergo_profile` | ファイル (`ergo_profile` の Chrome Trace JSON)、またはホスト提供の WS `{op:"publish", trace}` | WS `/profile/ws`: `publish` を全接続へ `trace` で配信 | 本書「`profile`」、[profile.md](../module/profile.md) |
| `pictor_perf` | — (Pictor の `PerfQueryAPI`) | ホスト提供: WS `{op:"publish", snapshot}` か `POST /pictor_perf/api/publish` | WS `/pictor_perf/ws` へ `snapshot` を配信。REST `GET /pictor_perf/api/snapshot` | [pictor_perf.md](pictor_perf.md) |
| `render_pipeline` | — (Pictor のプロファイル) | ファイル: `ERGO_PICTOR_PROFILE_DIR` の `*.profile.json`。GPU 時間はホスト提供の WS `{op:"timing"}` | REST `GET /render_pipeline/api/profiles`・`/api/profile/:file`、`POST /api/profile`。WS: 保存で `profiles-changed`、`timing` を中継 | [render_pipeline.md](render_pipeline.md) / [render_pipeline_system_b.md](render_pipeline_system_b.md) |
| `visus` | — (Pictor の描画定義) | ファイル: `VISUS_PROJECT_ROOTS` 配下の `*.visus.json` | REST `GET /visus/api/roots`・`/api/scan`・`/api/load`、`POST /api/save` (ルートの外は拒否)。WS: 保存を通知 | 本書「`visus`」 |
| `ui_layout` | `ergo_ui_layout` | ホスト提供: ホストが `POST /ui_layout/patch` と `GET /ui_layout/state` を自分で出す (既定 `http://127.0.0.1:8080`、`POST /ui_layout/api/bridge/config` で変更)。`ergo_custos` はこの 2 つを提供しない | REST `/ui_layout/api/bridge/{config,patch,pull}`・`/api/file/{open,save,svg}`。WS `/ui_layout/ws` へ `patch` / `document` を配信 | 本書「`ui_layout`」、[ui_layout.md](../module/ui_layout.md) |
| `vfx-suggest` | `ergo_particle` (設定の形) | アプリのみ + 任意で LLM (`ERGO_VFX_BACKEND`) | REST `GET /vfx-suggest/api/games`・`/api/catalog`、`POST /api/generate`・`/api/ks-emitter` (`ks-emitter` は legacy の L2)。WS なし | 本書「`vfx-suggest`」 |
| `lookdev` | `ergo_bind` (`variable` プラグイン経由) | リポ外のゲーム: `ergo::bind::Engine` で `look/...` カテゴリの変数と `look.apply` / `look.preset` / `look.capture_request` / `look.capture_path` を出す | REST `GET /lookdev/api/presets`・`/api/presets/<name>`、`POST /api/presets`・`/api/capture-dir`・`/api/post` (Concordia の 報告 へ画像と設定を投稿)。WS なし | [lookdev.md](lookdev.md) |
| `services` | Excubitor・Concordia (サーバ側から呼ぶ) | ワークスペースのプロフィールに書いたサービス | REST `GET /services/api/services`・`/api/services/<code>/logs`、`POST /api/services/<code>/control` (起動前に Concordia へテストの一報)。WS なし | [game-ops.md](game-ops.md) |
| `tuning` | `ergo_bind` (`variable` プラグイン経由) | リポ外のゲーム: 全カテゴリの変数 | REST `GET /tuning/api/versions?app=`・`/api/versions/<app>/<id>`、`POST /api/versions`。WS なし | [game-ops.md](game-ops.md) |
| `tables` | — (各プラグインの `IPluginDataTable`) | プロフィールの `tables` に書いたファイル (無ければ Studio home)。比較は `variable` 経由のゲームの変数 | REST `GET /tables/api/{tables,table,versions,version,live}`、`POST /api/table`・`/api/restore` (変更系は手元の口だけ)。WS なし | [data-tables.md](data-tables.md) |
| `git` | git (子プロセス) | プロフィールに書いたリポジトリ | REST `GET /git/api/repos`・`/api/repos/<i>/{status,log,branches}`、`POST /api/repos/<i>/{fetch,pull,push,switch,commit}` (変更系は loopback の Host だけ)。WS なし | [game-ops.md](game-ops.md) |
| `assets` | — | ファイル: プロフィールの `assets` に書いたフォルダ (読み取りのみ) | REST `GET /assets/api/roots`・`/api/list?root=&dir=`・`/api/file?root=&path=` (画像と小さな文字ファイルだけ)。WS なし | [web.md](web.md) |
| `asset_import` | Visus 一覧 | 同名素材の集約、Pictor による増分解析、Visus v2 の登録、モデル表示窓とサムネイル | REST `GET /asset_import/api/list`・`/api/detail?name=`・`/api/thumbnail?name=`、手元の口で `POST /asset_import/api/import`・`/api/preview?name=`・`/api/capture?name=` | [取り込み設計](../../plan/2026-11-23-studio-launcher-and-devserver.md#c2-取り込んだアセットの自動解析と画像付きの-visus-一覧) |
| `web` | — | アプリのみ (他のプラグインの API を使うブラウザのページ) | ページ `GET /web/`、`GET /web/api/config`。公開は Cloudflare Access 経由 (`ERGO_STUDIO_PUBLIC_HOSTS`) | [web.md](web.md) |
| `play` | Odeum `odeum_remote_play` (`ERGO_ODEUM_SOURCE_DIR`) | 子プロセス: プロフィールの `play` に書いたビルド・実行のコマンド、ゲームの窓 (ffmpeg で撮影) | REST `GET /play/api/{health,targets,ice}`・`/api/targets/<name>/logs`、`POST /api/targets/<name>/{build,run,stop}`。WS `/play/ws` (offer → answer、key / pointer / wheel、state) | [play.md](play.md) |
| `sfx_lab` | — | アプリのみ (ブラウザの中で合成・再生する物理モデル効果音ラボのページ) | ページ `GET /sfx_lab/`。GET のみで状態なし。WS なし | [sfx_lab.md](sfx_lab.md) |
| `bgm_lab` | — (LUDIARS Sonus の楽譜データの再生器を WebAssembly にして同梱) | ファイル: `ERGO_BGM_DIR` の `songs.json` (読み取り) と `tones.json` (音色の保存) | ページ `GET /bgm_lab/`、`GET /bgm_lab/songs.json`、`POST /bgm_lab/api/tones` (変更系は Studio の変更ガード付き)。WS なし | [bgm_lab.md](bgm_lab.md) |
| `lesson` | `ergo_bind` (`variable` プラグイン経由) | odeum-lesson (授業の進行) と、`variable` に接続したゲーム | REST `/lesson/api/*` (変更系は loopback の Host・同一 Origin・JSON のみ)。WS なし | [lesson.md](lesson.md) |
| `vfx-breed` | `ergo_particle` (設定の形) | アプリのみ + 任意で LLM (方向指示) | REST `POST /vfx-breed/api/generation`、`GET /api/seeds`・`/api/genes`。WS なし | 本書「`vfx-breed`」 |
| `scene_editor` | `ergo_scene` | リポ内クライアント: `ergo_scene_link` (`include/ergo/scene/editor_link.h`) | WS `/scene_editor/ws`: エンジンが `{op:"scene", id, json}` を送り、UI の `{op:"patch", scene_id, actor_id, field, value}` をそのシーンの持ち主へ転送。REST `GET /scene_editor/api/scenes` | [scene_editor.md](scene_editor.md) |
| `situation` | `ergo_situation` (`ergo_situation` を組むビルドだけ) | ファイル: プロフィールの `situation` に書いた 3 つのフォルダ。リポ内クライアント: `ergo_situation_link` (`include/ergo/situation/link.h`) | REST `GET /situation/api/{set,situation,check,stages,lock,files,live}`、`POST /api/{situation,situation/delete,stage,stage/delete,lock/assign,export}` と `/api/live/{pin,unpin,preview,preview_clear,fact,stage,stage_clear,capture,reload}` (変更系は手元の口だけ)。WS `/situation/ws`: ゲームが `hello` / `state` / `ack` / `stage_report` を送り、Studio の要求を `ack` で返す | [situation.md](situation.md) |
| `log` | `ergo_log` | リポ内クライアント: `ergo_log_live` (`include/ergo/log/live_sink.h`) | WS `/log/ws`: エンジンが `hello` と `lines` を送り、UI は接続時に `backlog`、以後 `lines`。REST `GET /log/api/apps`・`/api/lines` | [log.md](log.md) |
| `musa_melpomene` | — (Ars-Musa Melpomene) | GitHub の REST (Issue / PR / レビュー / Actions)。設定は `<home>/.ars/melpomene/settings.json`、トークンは OS の資格情報ストア | REST `/musa_melpomene/api/{config,issues,issue,issue/update,issue/close,comments,issues/by-scene,issues/by-object,issues/near,cache-stats,notifications,pulls,reviews,runs,milestones,user}`。トークンは書き込みのみ。WS なし | 本書「`musa_melpomene`」 |
| `musa_terpsichore` | — (Ars-Musa Terpsichore) | ファイル: `<home>/.ars/terpsichore/config.json`。コマンドサーバを Studio の中で起動・停止する | REST `/musa_terpsichore/api/{config,status,start,stop}`。WS なし | 本書「`musa_terpsichore`」 |
| `musa_thaleia` | — (Ars-Musa Thaleia) | ファイル: `<home>/.ars/spec` 配下の Markdown | REST `/musa_thaleia/api/{tree,document,render,categories,search,script,rescan}` (render は HTML でなくブロック + 目次の JSON)。WS なし | 本書「`musa_thaleia`」 |
| `sonus` | — (LUDIARS Sonus の `Sonus::tool_core`。Sonus を取り込んだビルドだけ) | リポ外のゲーム: Sonus のライブリンク (接続先は `ERGO_SONUS_HOST` / `ERGO_SONUS_PORT`) | REST `GET /sonus/api/state`、`POST /api/{connect,disconnect}`・`/api/mixer/{bus,undo,redo}`・`/api/overrides/{revert,revert-all}`・`/api/recording/{start,stop,save}` (変更系は Studio の変更ガード付き)。WS なし | [sonus.md](sonus.md) |
<!-- plugin-matrix:end -->

ポートを変えた場合 (`PORT`) は、エンジン側クライアントの `connect` にも同じポートを渡す。

## 現行プラグイン (組み込み・汎用)

### `services`
- 開いているプロジェクトのプロフィールに書いた Excubitor のサービスを起動・停止・再起動し、ログを見る。仕様は [game-ops.md](game-ops.md)

### `tuning`
- ゲームが `ergo_bind` で出す全変数の調整と、その値の版 (保存・差分・戻す)。仕様は [game-ops.md](game-ops.md)

### `tables`
- 使っているプラグインが宣言したデータテーブルを、形に沿って検証しながら編集・版の保存と復元・動いているアプリとの比較をする。
  仕様は [data-tables.md](data-tables.md)

### `situation`
- 場面の定義 (条件・絵と音の値・要るアセット)・再現レシピ・アセットの対応表を編集・検査・保存し、動いているゲームをその場面にして確かめる。
  読み書きはプロフィールの `situation` の 3 つのフォルダの下だけ。仕様は [situation.md](situation.md)

### `git`
- プロフィールに書いたリポジトリの状態・履歴・ブランチ・コミット・pull・push。変更系はこの PC (loopback の Host) からだけ。仕様は [game-ops.md](game-ops.md)

### `assets`
- プロフィールの `assets` に書いたフォルダのアセットを一覧し、画像と文字のファイルを見せる。読み取りのみ。仕様は [web.md](web.md)

### `asset_import`

Actio `actio:3ce4ecf9-5b7c-4630-8453-c4c69ae941f3`。プロフィールの `"import": "assets/incoming"`
はプロジェクトルートから解決する。同じフォルダの同じベース名を一組として、GLB、glTF、FBX、OBJ の順で
モデルを選ぶ。残りのファイルと同名の `.blend` はパスを `metadata.import.source_files` に記録する。
`.blend` だけの組は取り込み対象外。Pictor で解析した結果を `.ergo-visus/<name>/<name>.visus.json` に保存する。
選択したパスと SHA-256 が同じなら解析結果を再利用する。自動生成時の内容は同じフォルダの `import.json` に保存し、
生成済みの Visus が編集されていればそのまま保持する。登録先は `IAssetCatalog` を介して差し替えられる。

`GET /asset_import/api/list` は名前、種類、子、内容の版、撮影状態とスキップ理由を返す。
`GET /asset_import/api/detail?name=` は定義を返す。`GET /asset_import/api/thumbnail?name=` は
現在の版に対応する PNG を返し、未撮影または更新後の撮影待ちは 404 を返す。
表示と撮影の POST は窓へ依頼を渡すと 202、窓がない構成では `{"status":"uncaptured"}` を返す。
選択したモデルまたは定義の内容が変わると撮影済みの版は無効になり、窓のある構成では再撮影を依頼する。

取り込みは Pictor と Lorica が有効な構成で使える。指定の Studio ビルドでは Odeum が取得する
Lorica を共有する。モデル表示窓は Tela ランチャーのある Vulkan 構成で有効になる。
撮影時はモデルのメッシュとマテリアル色を使う。テクスチャ参照と Visus のシェーダは詳細で確認できる。
解析と撮影は FBX、OBJ／MTL、静的な glTF 2.0／GLB に対応する。OBJ の `map_Kd` と glTF の
`baseColorTexture` はパーツの `metadata.texture.diffuse` に記録する。glTF の埋め込み画像は
モデル内の参照として記録する。選択したモデルを解析できなければ理由付きでスキップし、同名の下位形式への
切り替えは行わない。表示・撮影の依頼でモデルのローダーが使えない場合は 422 を返す。
現在の Pictor では、ノード名の直後にコロンがある ASCII FBX は読み込みエラーになる。

モデル表示窓はポーズカメラを持つ（`plugins/asset_import/pose_camera.{h,cpp}` と
`asset_preview.vert`）。メッシュは正規化モデル空間（XZ 中心、足元 y=0、頭頂 y=1）で GPU へ渡し、
頂点シェーダがカメラ方位・仰角から決まる重みで頂点を変形する。ローアングルでは脚の伸長と
胸張り、ハイアングルでは圧縮と頭部強調、斜め・真横では上体のツイストと頭のカメラ向き、
正面では肩幅強調とコントラポスト風の重心移動が滑らかに遷移する。窓ではドラッグで回転、
ホイールで距離、数字キー 1〜6 でプリセット（正面ヒーロー／ローアングル煽り／
ハイアングル見下ろし／斜め45°／真横プロフィール／背面、FOV も連動）、`[` `]` で変形量、
`P` で変形の ON/OFF、`B` で呼吸の揺れ、`R` でリセット。表示・撮影の POST は
`preset`・`azimuth`・`elevation`・`fov`・`amount` クエリでカメラを指定でき、指定時は
変形込みで撮影する。指定なしの撮影は従来どおり中立（変形なし）で、サムネイルの比較可能性を保つ。

描画はモデル側ビューア（バン子・翠姫の `banko.js`）のセルシェーディングを再現する。
GLB は Pictor を介さず直接読む（`plugins/asset_import/glb_preview.{h,cpp}`）ことで、UV・
頂点色（アルファは影の付きやすさ）・`_OUTLINE` 法線・マテリアル `extras`
（`base`/`shade`/`line`/`lw`/`bias`/`rim`/`alpha`/`tex`/`flat`/`double`/`crystal`）・
埋め込み PNG テクスチャ・スキニング（レストポーズで CPU 適用）を保持する。
フラグメント（`asset_preview.frag`）は二値セル影（`smoothstep(.49,.51, …)`）と
リムライト、FLAT、CRYSTAL（フレネル＋スペキュラ）を実装し、光方向はカメラ方位に
連動して回る。輪郭線は `_OUTLINE` 法線方向へ画面上一定幅（実寸上限つき）で押し出す
背面パスで描く。色は linear で計算し sRGB 出力、トーンマッピングなし。
シャドウマップによる落影、接地影、結晶グローは未実装。GLB 以外（FBX/OBJ/glTF）は
従来どおり Pictor 経由で、マテリアル色のみの簡易セル影になる。

モデル表示窓は表示モードを持つ（`PreviewDisplayMode`、`pose_camera.h`）。
セル影／ワイヤーフレーム／セル影+ワイヤーフレーム／数式ワイヤーフレームの
4 モードで、窓では `W` で循環、`7`/`8`/`9`/`0` で直接指定、撮影 API では
`?mode=cel|wire|celwire|formula`（互換の `?wire=1|0` も可、`mode` 優先）で
指定する。ワイヤーフレームは重心座標＋`fwidth` のフラグメント描画で
（`fillModeNonSolid` 不要）、単体時は薄い面塗りの上に線を引いて輪郭線パスを
止める。ポーズ変形は全モードに適用される。

顔フィーチャの手続き描画（`plugins/asset_import/face_feature.{h,cpp}`）は既定 OFF で、
窓では `F`（フラグメント SDF）／`T`（+テセレーション変位、不可環境では
フラグメントへフォールバック）、撮影 API では `?face=1|2|0` と
`?facepreset=generic|banko|suihime` で指定する。顔テクスチャの目・鼻・口を
肌色へ戻し、眼球中心まわりの楕円開口 SDF 等で描き直す。補正量は顔を Y 軸
36 分割した正面 18 セクタ分を左右対称前提の 9 キー（yaw 0〜80°、10°刻み）で
持ち補間する（近側の目は伸びるため狭め、遠側は広げて鼻寄せし横顔でフェード、
口は部分 1/cos 補正、横顔では弧を平らにして幅補正も解き唇が閉じた一本線に
収束、色は薄いピンク）。バン子プリセットは馬面っぽさを抑えるため縦配置を
詰め（目を少し下げ鼻・口を上げ、目〜口間隔 0.213→0.197 v）、下顔面の頂点を
顎で最大約 5mm 持ち上げて顎自体も短く見せる（首へフェード）。眼鏡（材質名 `glasses`/`lens`）は同じセクタ表で
耳付近の鉛直軸まわりにカメラ側へ回転＋幅スケール＋前押しして SDF の目に
追従させる（顔 OFF では無効。yaw 60°以降は回転・前押しを元の位置へ戻す。
バン子の目は CLIP STUDIO 記事（clipstudio.net/oekaki/archives/152284）の
女性タイプ「凛とした目」で描き直してある（目尻が横へ鋭く尖り、太い上まつ毛
帯がほぼ直線の上辺に乗り、虹彩は開口幅の約 56% で下部に淡い帯、縦長の
瞳孔、主ハイライトは目尻側上部の虹彩縁、下まぶたの下にまばらな短い
下まつ毛。色はバン子のルビー赤系のまま）。バン子は目を描画位置
だけ少し寄せ（中心オフセット 0.177→0.171 u）、眼鏡フレームを全 yaw で
0.972 倍に狭めてレンズ中心を目に合わせる。アイラインと虹彩内部は
プリセット別のパラメータ（開口上半分の超楕円指数・まつ毛帯スケール・
根元/毛先アルファ・つり目シアー・ウィング位置・下部発光・瞳孔スケール・
ハイライト位置・下まつ毛）で、バン子だけ凛とした目に合わせてあり（開口
0.082×0.052 u/v、虹彩半径 0.046 u、シアー 0.015 v/半幅で目尻が目頭より
0.030 v 上、帯 1.75 倍・根元アルファ 1.0 で毛先の透けは維持、上辺は指数
3.0 でほぼ直線、ウィングは横へ長く鋭く跳ね上げは弱い）、翠姫・汎用は
既定値のまま変わらない）。バン子はさらに
正面（|yaw| 20°まで全量、50°で消失）で顎をシャープに見せる頂点変形を持つ
（口より下の顎頂点を中心線へ最大 14% 寄せ、顎先を少し下げて点を作る。
モデル自体は丸い顎のまま、斜め・横顔は無変形）。顔 SDF ON 時は品質パスも
効く（Elegantia 品質カタログ G13 肌の暖色透過・G16 髪の方向性シアー・
G26 顎下の接触影・G33 出力ディザ・G34 fwidth による SDF 縁 AA。既定の
塗りテクスチャ描画は不変）。品質パスには肌マテリアル（face/skin）向けの
SSS 近似とプロシージャル肌テクスチャも含む（`preview_shading.h`
`skin_sss_term` / `skin_procedural`、シェーダと撮影 Python に同式ミラー）。
SSS はセル影境界の暖色終端帯（wrap 幅 dot(N,L) 0.34）と、薄部透過
（Barré-Brisebois 型、厚みは斜入射・下向き面による近似）＋粗さ変調の
肌スペキュラをセル色へ加算合成し、SDF の目・唇には肌色マスクで効かせない。
プロシージャル肌はモデル空間 3D value-noise fbm（血色の斑・色むら・
微細凹凸バンプ・毛穴、細部はピクセルフットプリントでフェード）で、
UV の無い skin マテリアルにも効く。プリセット限定ではなく肌マテリアル
共通（翠姫も顔 SDF ON 時に効く）。窓では `G`、撮影 API では
`?glasses=1|0` で単独に切れる。

Mj（Majyuyo）室内シーン想定の4点ライティングを opt-in モードとして持つ
（`MjLightingParams`、`pose_camera.h`。既定 OFF で単一のカメラ連動光は不変。
窓では `L`、撮影 API では `?light=mj|off` と `?lights=0..15` の
光源マスク）。前提はキャラクターの手前（カメラ側）に窓があり昼光の
採光が入る室内で、前面のリフ光と環境光はその窓採光として解釈する:
(1) 上部からの平行光源（主光、セル影分割を維持）、(2) 蝶ネクタイ中心に置かれる炎ブローチの
ポイントライト（炎色、距離減衰 `1/(1+(d/r)^2)`、wrap 拡散で顎下・首へ
届き、強さと位置が揺らぐ）、(3) 窓からの昼光リフ光（前面左上からの
広い wrap 拡散の面光源感、昼光色、軽い窓枠バーの影）、(4) 主に上方向
からの半球環境光（上は昼光色、下は暖色の弱い照り返し）。合成は
アルベドへの照度係数で、チャンネルごとにソフトキャップして白飛びを
抑える。品質パス・SSS・髪シアーは主光を基準にし、肌にはブローチ光の
暖色散乱が加わる。光源パラメータは `PreviewFrame` の `mj0..mj7` で
撮影ごとに上書きできる。式は `preview_shading.h`
`mj_lighting_factor`、シェーダ、撮影 Python に同式ミラー。

数式ワイヤーフレームは Figmentum の Eigenloft による数式近似
（`plugins/asset_import/formula_wireframe.{h,cpp}`、Pictor/GLFW 非依存の
純粋ロジック）。パーツ（ドロー）ごとに水平スライス（既定 dy=3mm 実寸、
三角形は y 範囲でバケット化）→輪郭抽出→lobe 追跡→位相合わせ
（重心からの +x レイ原点・CCW）→64 点リサンプル→楕円フーリエ記述子
（Kuhl-Giardina 解析積分、M=10、逸脱超過 lobe のみ 16）→PCA
（K 最大 6、shapeTol=1mm の実測逸脱で停止）→重み曲線の
Douglas-Peucker ノット間引き（knotTol=1mm）を行い、ノット高さのリング＋
位相縦線 8 本/lobe を `LINE_LIST`（`asset_preview_line.{vert,frag}`、
深度テストあり、線色はパーツの line 色か base 色）で描く。このモードでは
通常メッシュと輪郭線は描かず、数式線のみを描く。生成はシーンリビジョン
ごとに初回表示時に 1 回だけ行ってキャッシュし、パラメータ数・線分数・
輪郭 RMS・生成時間をログに出す。バン子 v5 で 32,693 実数（float32 で
127.7KiB、GLB 比 1.21%）・輪郭 RMS 1.17mm、翠姫 v5 で 37,087 実数
（144.9KiB、2.23%）・0.80mm、生成は各 1 秒前後。

既知の限界: 開輪郭パーツは数式に含まれない。端点ギャップ 2mm 以下の
開輪郭は閉じて採用するが、それ以外は除外して統計に数える
（Figmentum の `open_shell`/`ribbon_fit` は未移植）。バン子では
skirtline・skirtdark・bowline・lens、翠姫では gold・lens が丸ごと欠落し、
プリーツ等の高周波断面は平滑化される。UV・テクスチャ・法線・スキニングは
保存されず、色はパーツ単色のみ。lobe 追跡ゲートは Figmentum の顔前提
既定値ではなく全身向けに緩めた値を使い、重心は PCA 係数ベクトルに
畳んでいる（詳細と逸脱理由は `formula_wireframe.h` のコメント）。

### `web`
- ブラウザで開く Studio (アセット・ライティング・調整値・ゲームの起動と遠隔プレイ)。Cloudflare Access で限定公開する。仕様は [web.md](web.md)

### `play`
- プロフィールの `play` のゲームをビルド・実行・停止し、窓の画面を WebRTC で送って、キーボードとマウスで操作する。遠隔プレイの本体は Odeum の `odeum_remote_play`。仕様は [play.md](play.md)

### `studio`
- デスクトップでゲームを AI と作る画面。LUDIARS の各サービス (Cc / Actio / Br / Curare / Revisor /
  Excubitor) と Ergo Studio のプロセスから話す。仕様は [studio.md](studio.md)

### `particle`
- 旧 `tools/particle-editor/` の移植
- 単一 `ParticleEffectConfig` を保持し、すべての WS 接続に `state` を配信
- UI ↔ engine client (`ergo_particle_link`。`ergo_particle` 本体はソケットを持たない)
- 設定の形と値域は `particle_schema.{h,cpp}` の 1 表で、`vfx-suggest` の sanitize と
  `vfx-breed` の遺伝子が共有する

### `variable`
- 旧 `tools/variable-editor/` の移植
- `BIND_VAR()` 登録を受ける engine ↔ UI ハブ
- `hello` メッセージでロール (`engine` / `ui`) を識別

### `rive`
- `.riv` のメタ情報 (アートボード / state machine / アニメーション) を中継する。
  サーバは開いているファイルのメタ情報を全接続へ配るだけ。
  仕様は [rive.md](rive.md)

### `profile`
- `ergo_profile` が書いた Chrome Trace Event JSON をタイムライン表示する
  (フレームグラフ + カウンタトラック)。WS の `publish`
  は直近のトレースを他の接続へ配るだけ。仕様は [profile.md](../module/profile.md)
  の「タイムライン UI」

### `pictor_perf`
- Pictor の `PerfQueryAPI::export_json()` の性能スナップショット (SoA のアライメント・
  帯域・バッチ適格性・GPU 時間) を表示する。ホストが WS か HTTP で publish する。
  仕様は [pictor_perf.md](pictor_perf.md)

### `render_pipeline`
- Pictor の `*.profile.json` (`ERGO_PICTOR_PROFILE_DIR`) を単一のノードグラフで表示・編集し、
  保存する。仕様は [render_pipeline.md](render_pipeline.md) と
  [render_pipeline_system_b.md](render_pipeline_system_b.md)、ディレクトリの指定は
  [plugin-data-roots.md](../../setup/plugin-data-roots.md)

### `visus`
- 各プロジェクトの `assets/visus/*.visus.json` (Pictor の描画定義) を一覧・編集する。
  ルートは `VISUS_PROJECT_ROOTS` (`;` 区切り、未設定なら cwd)。全 API は
  `plugins/common/safe_path.h` の `resolve_within` でルートの外へ出るパスを拒む。`geometry.kind ==
  "custom"` はフォームで、それ以外は生 JSON で編集する

### `ui_layout`
- `ergo_ui_layout` の `*.uilayout.json` を Figma 風に編集する (キャンバス・階層・
  プロパティ・ファイル入出力。ファイルはツールの cwd の外へ出られない)
- 実行中のゲームとの往復は **ホストが出す HTTP** を経由する: 編集は
  `POST /ui_layout/api/bridge/patch` → ホストの `/ui_layout/patch`、取り込みは
  `POST /ui_layout/api/bridge/pull` → ホストの `/ui_layout/state`。既定の転送先は
  `http://127.0.0.1:8080` で、`POST /ui_layout/api/bridge/config` で変える。
  `ergo_custos` のブリッジは `/health` / `/screenshot` / `/key` だけで、この 2 つは
  提供しない。仕様は [ui_layout.md](../module/ui_layout.md)

### `vfx-suggest`
- ゲームとシーンの文脈から LLM で `ParticleEffectConfig` のプリセットを作る
  (`POST /vfx-suggest/api/generate`)。結果は `particle_schema` の値域で丸め (`vfx_sanitize.cpp`)、
  プレビューは `particle` プラグインの WS へ送る。LLM のバックエンドは
  `ERGO_VFX_BACKEND` (`cli` のみ。`claude` CLI を `CLAUDE_BIN` で呼ぶ) と `ERGO_VFX_MODEL`
  ([config-reference.md](../../setup/config-reference.md))
- `ks_export.cpp` (`POST /vfx-suggest/api/ks-emitter`) は特定タイトル向けの書き出しで、
  ホストの plugin pack へ移す予定の legacy (`spec/architecture/domains-and-ux.md` §5 の L2)

### `vfx-breed`
- エフェクトを「選んで育てる」対話的進化。 変異体を並べ、 人間が選んだ個体を親に
  次世代を作って `ParticleEffectConfig` を詰める。 適応度は人間の目そのもので、
  自動の品質指標・画像類似度は持たない。 `vfx-suggest` (文章 → LLM → 設定) と並ぶ
  もう 1 つの作り方で、 両者は排他ではない (vfx-suggest の結果を起点にできる)
- 配置: `tools/studio/plugins/vfx_breed/` (id は `vfx-breed`)。 schema は `particle_schema` の
  `ParticleEffectConfig` をそのまま使い、 数値の値域の 1 表を vfx-suggest の sanitize と
  共有する (重複実装しない)
- 遺伝子 (`breed_genes.cpp` / `breed_genome.cpp`): 数値項目 (emission / initial / overLife /
  forces) を値域で 0..1 に正規化したもの。 `emission.rate` / `maxAlive` は対数尺度、
  発射方向と色相は環状 (0 と 1 が同じ)。 色 3 つ (`initial.color` /
  `overLife.colorStart` / `colorEnd`) は HSV + alpha の 4 遺伝子ずつ。
  `render.blend` / `render.shape` は離散遺伝子。 `positionShape` / `svgSource` /
  `svgScale` は遺伝子にせず親から引き継ぐ。 戻すときは値域に丸め、
  `speedMin ≤ speedMax`・`lifetimeMin ≤ lifetimeMax` を保ち、 `maxAlive` は整数にする
- 世代 (`breed_ops.cpp`): 既定 8 体 (4〜16)。 親が 1 体なら変異だけ、 2 体以上なら
  子ごとに相異なる 2 親を選んで一様交叉 → 変異。 変異 (`breed_ops.cpp`) は正規化空間で
  `strength × (bias + N(0,1))`、 離散遺伝子は `min(0.25, 0.5 × strength)` の確率で
  反転。 乱数は seed 付きの決定的 RNG (mulberry32、`breed_rng.cpp`) で、 同じ入力と seed なら同じ子。
  seed を省くとサーバが決めて応答に載せる
- 方向指示 (`breed_direction.cpp`): 自由文 (例「もっと鋭く短く」) が付いた
  ときだけ、 LLM に「どの遺伝子をどちらへ動かすか」 の重み (-1..1) だけを返させ、
  変異の平均をずらす。 LLM は値そのものを作らない。 バックエンドは vfx-suggest と同じ
  `ERGO_VFX_BACKEND` (`cli`) / `ERGO_VFX_MODEL`。 LLM が無い・失敗したときは
  `direction.status` が `unavailable` / `failed` になるだけで、 進化はそのまま動く
- API (サーバは状態を持たない。 履歴は UI 側):
  - `POST /vfx-breed/api/generation` — `{ parents, selected?, direction?, strength?,
    seed?, count?, generation? }` → `{ ok, children: [{ config, parents }], seed,
    generation, direction: { status, weights?, reason? } }`。 `selected` は parents の
    添字 (省略で全部)、 親が無ければ既定エフェクトが親
  - `GET /vfx-breed/api/seeds` — 起点 (既定エフェクト + vfx-suggest のカタログ)
  - `GET /vfx-breed/api/genes` — 遺伝子表 (id / 値域 / 尺度)
  - `GET /vfx-breed/api/health` — 方向指示 (LLM) の状態
- UI: 起点 (既定 / カタログ / particle エディタの現在値 / JSON 貼り付け) →
  世代のグリッド、 複数選択、 方向の自由文、 変異の
  強さ、 体数、 seed、 次世代ボタン、 世代履歴 (戻れる。 古い世代から育てると以降の
  履歴は置き換わる)。 各個体は particle プラグインの WS (`replace`) へ送ってエンジン
  側で即プレビュー、 JSON 書き出し、 vfx-suggest の `ks-emitter` での書き出しができる
- テスト: `tests/studio/test_studio_vfx_breed.cpp`

### `scene_editor`
- `ergo_scene` のシーンをツリー表示し、アクターのフィールドを編集する。エンジン
  (`ergo_scene_link`) が publish したシーンだけを見せ、UI のパッチはそのシーンを
  publish したエンジンへ転送する。エンジンが `Scene::apply_patch` で適用して
  publish し直すので、UI は常にエンジンの状態を表示する。仕様は
  [scene_editor.md](scene_editor.md)

### `log`
- 動作中の `ergo_log` の行を表示する。エンジン (`ergo_log_live` の `LiveSink`) ごとに
  直近 10k 行のリングを持ち、切断後も残す。レベル・文字列・フレーム範囲で絞り込む。
  仕様は [log.md](log.md)

### `musa_melpomene`
- Ars-Musa Melpomene (ゲーム側の Issue 管理) を Studio に取り込んだもの。GitHub の
  Issue をシーン・オブジェクト・座標で引けるようにキャッシュし (`ticket_cache.cpp`)、
  PR のレビューと Actions の実行を通知としてまとめる (`notification_tracker.cpp`)
- 設定は `<home>/.ars/melpomene/settings.json`。GitHub トークンは設定ファイルに書かず
  OS の資格情報ストア (Windows は Credential Manager) に置き、`GET /api/config` は
  `has_token` だけを返す

### `musa_terpsichore`
- Ars-Musa Terpsichore のコマンドサーバを Studio から設定・起動・停止する。
  設定は `<home>/.ars/terpsichore/config.json`。`POST /api/start` は設定の host:port に
  bind し (起動中なら 409)、`POST /api/stop` で止める

### `musa_thaleia`
- Ars-Musa Thaleia (仕様書ビューア) を Studio に取り込んだもの。LUDIARS の
  Thaleia (トレーサビリティサービス) と区別するため `musa_` を付けた。
  `<home>/.ars/spec` 配下の Markdown をツリー・カテゴリ・全文検索で引き、描画は
  HTML ではなくブロックと目次の JSON で返す (`markdown_*.cpp`)。スクリプト名から
  対応する仕様書も引ける (`GET /api/script?name=`)

> `placer` / `terrain` / `acstage` は AdventureCube 固有のため Ergo から
> 分離し、`AdventureCube/tools/ac-web/plugins/` の plugin pack へ移設した。
> 仕様は AC リポ側を参照。


## ランチャー (プロジェクトの選択)

設計: [2026-11-23-studio-launcher-and-devserver.md](../../plan/2026-11-23-studio-launcher-and-devserver.md) の A、
様式: [2026-11-23-studio-gen5-intake.md](../../plan/2026-11-23-studio-gen5-intake.md) の 1。Unity Hub / Godot の
プロジェクトマネージャと同じく、**起動直後はランチャーだけ**を出し、前回のプロジェクトを自動では開かない。

- プロジェクト = ワークスペースプロフィール 1 つ。識別子はプロフィールファイルの絶対パス (`source`)。
- 一覧: 最近起動・追加した順 (`<studio home>/recent_projects.json`) → 見つかったプロフィール
  (`<studio home>/profiles/*.json`、`<ERGO_PLUGIN_DIR>/*.studio.json`) で最近に無いもの。
  行: 名前・root・様式・用途・最後に起動した時刻。ファイルが消えた行は「プロフィールが見つかりません」。
- 窓はランチャーだけ。行の操作: 「リモート開発サーバ起動」(配信中の行は「停止」) / 一覧から外す、と、パスを入れて追加。
  上に Web サーバの状態 (停止中、または手元の URL と、遠隔が有効なら転送先と公開名・tailnet 名の URL)。
  プロフィールが消えた行の起動ボタンは押せない。外す・追加は手元の画面だけに出す。
- ブラウザ (`/shell/`) は、プロジェクトが開いていればそのタブと帯、開いていなければランチャー (行は「開く」、
  `--headless` だけで起動したサーバ向け)。
- キャッシュ `recent_projects.json`: `{"version":1,"projects":[{"source","name","root","style","domain","last_opened"}]}`。
  開いたら先頭へ、同じ `source` は 1 つにまとめ、上限 30。一時ファイルに書いて置き換える。読めない・形が違う
  ファイルは空として扱い、**原本を上書きしない** (この起動中の変更はメモリだけ、ランチャーに注意を出す)。
- 様式 (`style`): `unity` / `cpp-ludiars` / `cpp-other` / `other`。プロフィールの `"style"` があればそれ、無ければ
  root を見て判定する (`include/ergo/studio/project/project_style.h` の `detect(FileProbe)`、純粋関数)。
- 用途 (`domain`): プロフィールの `"domain"` (`lesson` / `game` / `cglive` など。産業系は対象外、neco 2026-11-24)。
  用途の定義ファイルが、開いたプロジェクトで使うプラグインの組を決める ([domains.md](domains.md))。プロフィールの
  `"plugins"` はその組に足すプラグイン。用途で分岐するコードは書かない (定義はデータ)。
- インテーク: 行の「インテーク」で、その用途の点検項目 (用途ファイルの `intake`) を ある / 作れる / 足りない で並べ、
  手元の画面では「足りない分を作る」で決まった形のひな形を書く (既存のファイルは置き換えない)。開いている行は
  未導入のプラグインと取得元も出す ([intake.md](intake.md))。
- 開いた後の機能の画面 (タブ一覧と、上に帯: プロジェクト名・root・「ランチャーへ戻る」) は Web 側だけに出す。
  段 1 の暫定 (窓でタブを出す) は段 2 で外した。
- プラグインは開いたプロジェクトのプロフィールだけを見る: `services` / `tuning` / `git` / `assets` / `play` は
  `load_workspace_profiles()` を直接呼ばず `IProfileSource` (`tools/studio/plugins/common/profile_source.h`) を受ける。
  Studio では `OpenProjectProfiles` (開いているプロフィールを読む。未選択なら空)、テストでは `FixedProfiles`。

| 経路 | 内容 |
|---|---|
| `GET /api/launcher/projects` | `{open: {source, name, root, style, domain, plugins} \| null, projects: [{source, name, root, style, domain, last_opened, recent, missing, open}], notice}` (`plugins` は構成、[domains.md](domains.md)) |
| `GET /api/launcher/domains` | 用途の定義と読めなかったファイル ([domains.md](domains.md)) |
| `GET /api/launcher/intake` | 開いたプロジェクトの点検結果 (ある / 作れる / 足りない) と未導入のプラグイン ([intake.md](intake.md)) |
| `POST /api/launcher/intake/preview` | `{ids?}` → 作るファイルの中身 (書かない) |
| `POST /api/launcher/intake/create` | `{ids?}` → 足りないひな形を書く (loopback のみ、既存のファイルは置き換えない) |
| `POST /api/launcher/open` | `{source}` を開く (読めないプロフィールは 409) |
| `POST /api/launcher/close` | ランチャーへ戻る |
| `POST /api/launcher/add` | `{source}` を一覧に足す (開かない)。**手元の口のみ** (遠隔の口は 403) |
| `POST /api/launcher/remove` | `{source}` を一覧から外す (ファイルは残す。開いていれば閉じる)。**手元の口のみ** |

実装: `src/studio/project/` (`ergo_studio_project`: `recent_projects` / `project_catalog` / `open_project` /
`launcher` / `launcher_routes` / `project_style` / `dev_server` / `domain` / `project_plugins`)、画面は `src/studio/ui/launcher_view.cpp` (ViewBuilder のみ。
窓は `IDevServerControl` だけを見る)。
経路は `LauncherRoutes` がプラグインホスト (と `/shell/`) の前に置く。

## タブ UI (ネイティブ)

ウィンドウは左のサイドバーにプラグインを並べ、選んだもののタブを右に出す
(`src/studio/ui/studio_app.cpp`)。タブの中身は `IPluginView::build()` が `ViewBuilder` で組む
(ラベル・ボタン・一覧・テキスト入力 / 秘匿入力 / 複数行入力・折り返し。キー入力と Ctrl+V の
貼り付けはフォーカス中の入力欄へ入る)。

プラグイン自身が `view()` を持たないときは、exe が `tools/studio/views/` (`ergo_studio_views`)
のビューを id で付ける。ビューはプラグインの **自分の HTTP API** をプロセス内で
ワーカースレッドから呼んで描くだけで、プラグインのクラスには依存しない (外部 pack にも効く)。

| id | タブ |
|---|---|
| `studio` | プロジェクト (ソース状態・fetch / fast-forward・AI への指示)、タスク (登録・AI に実装させる)、実行、接続 |
| `log` | アプリ一覧と行 (level / 文字列 / frame で絞り込み、1 秒ごとの追従) |
| `musa_thaleia` | 文書ツリー・全文検索・描画した文書 |
| `musa_terpsichore` | 状態・起動 / 停止・設定の編集 |
| `musa_melpomene` | Issue 一覧と詳細・コメント・作成 / クローズ・通知・設定 (トークンは伏せ字) |
| `vfx-suggest` | ゲームを選びシーンを書いて生成 (LLM)、カタログ、プリセットを `particle` へ送る (`POST /particle/api/effect`) |
| 上記以外 (外部 pack を含む) | エクスプローラ: ヘルス、既知の GET エンドポイントのボタン、任意の要求 (method / path / JSON body) と応答の JSON 表示 |
旧版のシェル拡張 API (`window.ergo.shell`) と
Electron IPC は廃止した (ブラウザの iframe が無いため)。拡張はプラグイン (組み込み
または外部 pack) として足す。

## 廃止プラン (履歴) — `inspector` プラグイン統合は実施せず

当初は `inspector` を tools/ergo プラグインとして取り込む案 (Phase 2) を
検討したが、機能調査の結果 **`ergo_inspector` は `ergo_bind` の完全な
サブセット** と判定し、2026-04-21 に **inspector モジュール自体を廃止**
した。

| 機能 | bind | (旧) inspector |
|------|------|----------------|
| 型消し変数登録 | ✅ | ✅ |
| メタデータ (min/max/step/unit/read_only) | ✅ | ✅ |
| 値変化検出 → 自動 broadcast | ✅ (apply_pending_writes 経由) | ✅ |
| Actor tree 階層 | ✅ | ❌ |
| Win32 含む全 OS で同等動作 | ✅ | ❌ (Windows は dummy) |
| WS サーバ位置 | アウトバウンド (ergo_studio) | エンジン内蔵 POSIX |

新規ライブチューニング機能は `ergo_bind` + `tools/studio/plugins/variable/`
に追加する。

## 互換性

- 旧 `tools/particle-editor/` / `tools/variable-editor/` は **削除済み**
  (2026-04-20)。旧ポート (5173 / 5174) での接続試行は到達できないため、
  ホストアプリの接続先も同時に更新する必要がある。
- `ergo_bind::Engine::connect(...)` のデフォルト引数は
  `(host, 5170, "/variable/ws")`。
- 旧 `tools/ergo/` (Node / Electron) は **削除済み** (2026-11-06)。ポート・URL・
  WS のワイヤ契約はそのまま引き継いだので、エンジン側クライアントの変更は要らない。
  TypeScript の外部 plugin pack (`index.ts`) は読めなくなったので、C ABI の pack に
  作り直す。

## テスト

ctest (`tests/studio/`、mini-gtest)。hermetic で、一時ディレクトリとポート 0 を使い、
外部のサービスやネットワークに出ない (HTTP は `fake_http.h`、WS は `fake_ws.h`)。

| 場所 | 対象 |
|---|---|
| `test_studio_net.cpp` | HTTP パーサ・WS フレーム・request_guard・旧サーバ (terpsichore の command server が使う間) |
| `test_studio_ingress.cpp` | 口と入口: 手元の口の loopback の名前と Origin、手元の口に公開名・tailnet 名が来たら断る、公開名で Access のヘッダーが無ければ断る、tailnet 名で `Tailscale-User-Login` が無ければ断る、知らない Host と Origin の食い違いを断る、遠隔の口で断る操作 |
| `test_studio_web_server.cpp` | Web サーバ: ルート表に無い経路は 404、本文上限 (413)、遠隔の口は既定で無効、口はポートで決まる (遠隔の口で loopback 専用の操作を断る)、エンジンの WS クライアントが同じポートで話せる |
| `test_studio_host.cpp` | id と形の検査、ルーティング、`/api/health` の `rejected` |
| `test_studio_external.cpp` | C ABI の pack 読み込み (`fixtures/echo_pack.c`)、壊れたエントリ |
| `test_studio_plugins.cpp` ほか `test_studio_<plugin>.cpp` | 組み込みプラグインごとの API |
| `test_studio_studio_api.cpp` / `test_studio_studio_domain.cpp` | `studio` の API・台帳・接続図 |
| `test_studio_ui.cpp` | StudioApp のタブとクリック、窓はランチャーだけで、起動・停止しても窓にタブが出ないこと (GPU 無し) |
| `test_studio_project.cpp` | `recent_projects.json` の往復・並び・上限・重複・壊れたファイル・消えたプロフィール、ランチャーの操作、様式の判定、`/api/launcher/*` (add / remove は口で決まる)、DevServer の起動・停止・切り替え |
| `test_studio_profile_source.cpp` | `IProfileSource`: 開いたプロジェクトのプロフィールだけが見えること (`--project` で配信したプロフィールだけ)、様式の明示と判定 |
| `test_studio_shell_text.cpp` | フォントアトラスとテキストキャンバス (`ERGO_STUDIO_TEST_FONT`) |
