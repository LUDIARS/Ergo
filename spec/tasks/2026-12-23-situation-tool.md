---
task: シチュエーションの管理ツールと、状況を素早く再現する仕組み
project: Eg
kind: 実装
created: 2026-12-23
memory_links: []
---

# シチュエーションの管理ツールと、状況を素早く再現する仕組み

## 依頼 (neco, 2026-12-23)

- 「Ergoにシチュエーション管理用のツールを作って。」
- 「あとシーンやそれぞれのアセットつかってシチュエーション再現を高速にできる仕組みを提供するようにして」

## 設計

- 実装の設計: [`../plan/2026-12-23-situation-tool-and-stage.md`](../plan/2026-12-23-situation-tool-and-stage.md)
- 上位の設計 (統合設計): [`../plan/2026-12-23-situation-workflow.md`](../plan/2026-12-23-situation-workflow.md)

## 範囲

| PR | 中身 | 状態 |
|---|---|---|
| A | `ergo_situation` (コア)、`ergo_situation_stage` (再現)、`ergo_situation_link` (ゲームとのつなぎ)、`examples/situation_stage`、`SceneGraph::for_each_scene`、登録と仕様書 | マージ済み (PR #4808) |
| B | Studio の `situation` プラグインとタブ、用途定義と遠隔の口の登録、仕様書 | マージ済み (PR #4813) |
| 修正 | 定義の書き戻しでキーの値 (`channels`) が消える誤り (`src/situation/set_parse.cpp`)。配る用の書き出しにも値が入らなかった | `fix/situation-channels-write`。テストの実行で見つかった |

今回入れないもの: 記録と VLM の観察と区切り、Clio の解決と作成の依頼、絵と音へ当てる標準の役、提案と採用と確定の流れ。

## 完了条件

- [x] 実装の設計がこのブランチにある
- [x] PR A が審査を通ってマージされている (受入条件 T-1〜T-7、T-10 のうちコードとテストの記述で確かめられる分)
- [x] PR B が審査を通ってマージされている (T-8〜T-10)
- [x] テストは書いてあり、人の指示を受けて実行した (下の「テストの実行」)
- [ ] Studio の作り直しと起動し直しは Excubitor 経由で、人の指示があったときに行う

## テストの実行 (2026-12-23、人の指示による)

Windows、vcvars64 + Ninja + clang-cl 22.1.1 + lld-link、Release、`-DERGO_PACKAGES= -DERGO_BUILD_TESTS=ON -DERGO_BUILD_EXAMPLES=ON`。

| 構成 | 実行したもの | 結果 |
|---|---|---|
| main `d5878d8`、つなぎあり | `test_situation_*` 7 本、`test_scene`、`test_module_catalog`、例の `--check` | `test_situation_load_check` が 16 件中 2 件失敗 (`DefinitionRoundTripKeepsUnknownMembers`、`PackLeavesOutDescribeAndRunsTheSame`)。ほかは通過。例は差 0 |
| main `d5878d8`、つなぎなし (`ERGO_BUILD_SITUATION_LINK=OFF`) | `test_situation_*` 6 本、`test_scene` | 同じ 2 件が失敗。ほかは通過 (配るビルドで再現・ピン留め・試し・上書きが効かないことを見る組を含む) |
| PR B の作業場所 `511cbaa` | `test_studio_plugins` (151 件、うち situation 19 件)、`test_studio_views`、`test_studio_ingress`、`test_module_catalog` | 全部通過 |
| 修正後 (main `5991ce8` + この修正)、つなぎあり | 上の 12 本と例の `--check` | 全部通過。例は差 0 |

- 失敗の原因は実装。関数の引数に「`channels` が空でないか」の判定と `std::move(channels)` を並べていて、引数を評価する順によって判定が空になり、`channels` が書かれなかった。テストの期待値は変えていない。
- Studio の書き出しのテストは schema だけを見ていて、この誤りを見逃していた。書き出した pack に定義の値が入っていることの確認を 1 行足した。
- 実行していないもの: 修正後のつなぎなしの構成、例の `--studio`、Studio の起動とタブの操作 (T-8)、Linux の clang。

## 守ること

- このリポは公開。非公開のタイトルの名前・場面・素材の名前を、コード・文書・コミット・PR に書かない。例は架空の場面を使う。
- コンパイラは clang だけ。
- テスト・起動は人の指示があったときだけ行う。コンパイルが通ることの確認は行ってよい。
