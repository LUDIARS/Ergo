# Ergo プロジェクト — Claude Code ルール

## プロジェクト概要

Ergo はモジュラー型の C++17 フレームワーク + 付随する開発者ツール
(C++ ネイティブアプリ `ergo_studio` とプラグイン群)。
**全モジュール・全ツールを 1 つの main 系列に集約して開発する** (per-module の
長命ブランチは作らない)。 一方で **変更は必ず feat ブランチ + PR で main に
入れる** — main 直 push は禁止 (下記「ブランチ運用」参照)。

## 運用方針

### ブランチ運用 (例外なし)

- **main への直接コミット / push は禁止**。 全変更は短命な feat / fix / docs /
  chore ブランチを切って PR を経由する
  - 例外なし。 typo 修正・1 行の doc 修正でも feat ブランチ + PR
- 推奨ブランチ命名: `feat/<short-name>` / `fix/<...>` / `docs/<...>` / `chore/<...>`
- PR は Revisor の local PR (`Revisor/src/cli.mjs pr submit` / Concordia
  `POST /v1/prs/local`) で提出し、 審査通過で自動 squash merge される。
  main の履歴は 1 機能 1 コミットを目安に保つ
- うっかり main に直接コミットした場合は `git checkout -b feat/<name>` で
  退避 → `git checkout main && git reset --hard <prev>` で巻き戻してから PR
- 旧運用 (「main に直接 push」) は 2026-05-15 に廃止。 本ファイルが正

### コード配置の方針

- **全モジュール / 全ツールのソースは main 系列の 1 ツリーに置く**
  (per-module の独立ブランチは作らない。 長命ブランチで分散させない)
- 各モジュールは `include/ergo/<名>/`, `src/<名>/`, `tests/<名>/` に配置
- 開発者ツールは **ネイティブアプリ `ergo_studio` (`tools/studio/`) に統合**。
  新規ツールは単独の exe やパッケージではなく `tools/studio/plugins/<dir>/` に
  プラグインとして追加し、 `tools/studio/builtin_plugins.cpp` に登録する
  (詳細は `spec/feature/tool/ergo.md`)。 ライブラリは `src/studio/` +
  `include/ergo/studio/`、 テストは `tests/studio/`。 ゲーム固有のエディタは
  Ergo に入れず、 ホストリポの plugin pack (C ABI の共有ライブラリ、
  `include/ergo/studio/plugin_abi.h`) + `ERGO_PLUGIN_DIR` でロードする
- 仕様書は `spec/module/<名>.md`
- ドメイン定義 (Anatomia) の正本は `spec/domains/<名>.domain.json`。
  新しいトップレベルのソースディレクトリを足す PR では、 同じ PR で
  membership を更新する (詳細は `spec/domains/README.md`)
- メモリの運用の正本は `memory.architecture.json` (書式は AIFormat の
  `FORMAT_MEMORY_ARCHITECTURE.md`)。 生成・破棄・所有権を変える PR では同じ PR で更新する。
  C++ の契約の書き方は `contracts/README.md`

### 旧運用 (履歴保全のみ・参照禁止)

- `module/<名>` ブランチ群 (`module/input` / `module/particle` / `module/bind`
  など) は履歴保全のため残しているが、**新規コミット禁止**
- `module/inspector` ブランチも履歴として残すが、 `ergo_inspector` モジュール
  自体は 2026-04-21 に廃止 (機能は `ergo_bind` に完全吸収)
- 旧 worktree-per-module パターン (`git worktree add external/ergo/<mod>
  module/<mod>`) は使わない

### 新規モジュール追加手順

1. `git checkout -b feat/<モジュール名>` で main からブランチを切る
2. `spec/module/<名>.md` を `template/module_template.md` に従い作成
3. `include/ergo/<名>/`, `src/<名>/`, `tests/<名>/` を作成
4. トップレベル `CMakeLists.txt` に `add_library(ergo_<名>)` を追加
5. `module_list.md` / `module_list.yaml` に行を追加
6. (Studio のツールが要るなら) `tools/studio/plugins/<dir>/` にプラグインとして追加し、
   `tools/studio/builtin_plugins.cpp` に登録
7. 1 PR にまとめて Revisor local PR で提出 → 審査通過で自動 squash merge

### 横断変更 (モジュール + ツール)

schema や protocol の変更はモジュール側ヘッダとツール側コードを同一 PR (理想は
同一コミット) で更新する。バージョン分裂を防ぐため、必ず両方触ること。

## モジュール定義書

各モジュールは `spec/module/<名>.md` を持つ。`template/module_template.md`
の以下を含める:

1. 概要
2. カテゴリ (UI / ロジック / システム / ゲームオブジェクト)
3. 所属ドメイン
4. 必要なデータ
5. 依存
6. 変数
7. 作業 (入力 / 出力 / タスク)
8. テスト

不要な項目は省略してよい。

## ホストアプリからの取り込み

AdventureCube などの利用側は ergo リポジトリ全体を取り込む:

```cmake
add_subdirectory(<path-to-ergo>)
target_link_libraries(myapp PRIVATE ergo_input ergo_bind)
```

旧 worktree-per-module パターン
(`git worktree add external/ergo/<mod> module/<mod>`) は使わない。

## 開発者ツール (Ergo Studio) の起動

全ての開発者ツールは C++ ネイティブアプリ `ergo_studio.exe` (`tools/studio/`) に
統合済み (`particle` / `variable` プラグインなど)。

```bash
cmake -S . -B build -DERGO_PACKAGES=pictor -DERGO_PACKAGES_FETCH=ON -DERGO_PORTUS_SOURCE_DIR=<Portus>/cpp
cmake --build build --config Release --target ergo_studio
build/studio/ergo_studio.exe              # 窓 = ランチャー (Vulkan SDK が要る)。「リモート開発サーバ起動」で配信
build/studio/ergo_studio.exe --headless --project <profile.json>   # 窓なしで起動直後から配信、既定ポート 5170
```

LUDIARS の環境では Excubitor のサービス `ergo-studio` (`excubitor.catalog.yaml`)
から起動し、 手では起動しない。
旧 `tools/particle-editor/` / `tools/variable-editor/`、 旧 `tools/ergo/`
(Node / Electron、 2026-11-06 削除) は削除済み。
仕様は `spec/feature/tool/ergo.md` を参照。

## 注意事項

- `module/*` ブランチへの新規コミットは禁止 (履歴保全のみ)。 該当領域への
  修正は main から feat ブランチを切って PR で入れる
- 全変更は feat / fix / docs / chore ブランチ + PR を経由する (上記「ブランチ運用」)
- PR メッセージとコミットメッセージは丁寧に書く (Revisor の審査通過後、 自動
  squash merge で main の履歴にそのまま残る)
- README.md に最新のモジュール一覧と運用方針を反映する
- 横断変更 (モジュール側 + ツール側) は 1 PR (理想は 1 コミット) で行うのが原則

## コード規約 (Ergo 固有)

共通: `coding-conventions` skill (= `AIFormat/RULE_CODE.md`) を参照。 以下は Ergo 固有の上書き / 追加。

### モジュール構造
- **モジュールベース**: 機能は独立モジュール (`ergo_<domain>/`) に自己完結。 副作用は最小、 上層 (= consumer / tools) を import しない。
- **プラグイン拡張思考**: 機能追加は既存モジュール改修ではなく **新規モジュール / plugin** として外側に出す。 既存 plugin host (= `ergo_studio`、 `tools/studio/`) に新規実装を inject する形が default。 既存 file を触らず増やせる経路を最初に検討する。

### SOLID 全 5
- **S (Single Responsibility)**: 共通通り (1 モジュール / 1 ファイル / 1 責務)。
- **O (Open/Closed)**: 機能追加は extension point に plugin を足す形。 既存モジュール内に `if/else` で分岐を増やすのではなく、 新規 plugin で対応する。
- **L (Liskov Substitution)**: 子クラス / 派生 trait は親 interface の契約 (引数 / 戻り値 / 副作用 / 例外) を完全に守る。 子で例外を増やす / 戻り値型を狭めるのは LSP 違反。
- **I (Interface Segregation)**: client が必要な部分だけ薄く切る。 「大きい IRenderer 1 個」 ではなく `ICulling` / `IShader` / `IPass` 等に分離。
- **D (Dependency Inversion)**: 上層は **interface に依存**、 具象は DI / factory 経由。 module 内部の具象型を `tools/` から直接 import しない。

### レイヤ依存
- `ergo_<domain>/` 同士は cross-import 禁止 (= 共有ロジックは `ergo_core` / `ergo_shared` 等の下層に集約)。
- consumer (`tools/studio` / 外部ゲーム) は plugin host 経由のみ。

### 参照
- `coding-conventions` skill / [[project_ergo_redesign]] / [[project_ergo_tools]] / [[feedback_ergo_editor_plugin_pack]]
