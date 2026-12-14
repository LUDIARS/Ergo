# Ergo Studio: 用途 (domain) とプラグインの構成 {#SPEC-ergo-domains}

上位方針: [キュレーションとオーケストレーション](../../plan/2026-11-23-ergo-curation-and-data-tables.md) §2 / §4 の「次段」。

Studio は組み込みプラグインと plugin pack を起動時にすべて読み込み、**開いたプロジェクトの用途がそのうち
どれを使うか**を決める。用途に入っていないプラグインは、読み込んだまま「使っていない」扱いにする。

## 用途の定義 (データ)

用途ごとに JSON ファイル 1 つ。Ergo のコードに用途ごとの分岐は書かない (新しい用途はファイルを足すだけ)。

```json
{
  "id": "game",
  "title": "ゲーム開発",
  "extends": ["base"],
  "plugins": ["assets", "play", "tuning"],
  "intake": [ ... ]
}
```

- `id`: `[a-z0-9_-]`、64 文字まで。`title` が無ければ id を出す。
- `extends`: ほかの用途のプラグインも含める。親を先に、各用途を 1 回だけたどる。循環は切って理由を残す。
  知らない親は無視して理由を残す。
- `plugins`: プラグイン id (`[a-z0-9_-/]`。pack の id は `ludiars/acstage` のような `/` 付き)。重複は 1 つにまとめる。
- `intake`: その用途で点検する項目 ([intake.md](intake.md)。用途の読み込みでは配列であることだけを確かめ、項目の形はインテークが確かめる)。

### 置き場と読む順

1. `<exe dir>/domains/*.json`: Studio に同梱したもの (正本はリポジトリの `tools/studio/domains/`。ビルドで exe の隣へ写す)
2. `<studio home>/domains/*.json`: この PC の定義。同じ id なら同梱のものを置き換える
3. `<ERGO_PLUGIN_DIR の各フォルダ>/*.domain.json` (台帳で有効な pack のフォルダを含む): pack が持ち込む用途

1 つのフォルダに同じ id が 2 つあれば 2 つ目を使わず、読めない・形が違うファイルと一緒に「エラー」として出す。
ファイルはプロジェクトを開くたびに読み直す (編集は次に開いたときから効く)。

同梱の用途: `base` (Studio 自身・Web・変数・ログ・MUSA)、`lesson`、`game`、`cglive`。産業系は置かない (neco 2026-11-24)。

## プラグインの構成 (`plan_plugins`、純粋関数)

入力: 用途の集合、プロジェクトの `domain`、プロフィールの `plugins`、読み込んだプラグイン id (読み込み順)。

| 条件 | 結果 |
|---|---|
| プロジェクトが開いていない / `domain` も `plugins` も無い | 構成しない (`curated:false`)。読み込んだものを全部使う (用途を持つ前と同じ) |
| 知らない `domain` | 構成しない。全部使い、理由を `notes` に出す |
| それ以外 | `wanted` = 用途 (`extends` 込み) のプラグイン → プロフィールの `plugins`。`enabled` = `wanted` のうち読み込んだもの (読み込み順)。`missing` = `wanted` のうち読み込んでいないもの |

`missing` は「入れる必要がある pack」か「綴りの誤り」。入れるのはインテークの役目。

### プロフィールの `plugins`

```json
"plugins": ["particle", {"id": "ludiars/acstage", "source": "LUDIARS/AdventureCube:studio_pack@<40 桁 sha>"}]
```

用途の組に足すプラグイン。文字列か `{id, source}`。`source` は pack の取得元 (`plugin_source.h` の書式) で、
インテークが足りない pack を入れるときに使う。

## 適用

- `PluginHost` に `IPluginSelection` (`include/ergo/studio/host/plugin_selection.h`) を渡す。Studio では
  `ProjectPlugins` (`include/ergo/studio/project/project_plugins.h`) が開いているプロジェクトから構成を求める
  (プロジェクトの版が変わったときだけ求め直す)。
- 使っていないプラグイン: `/<id>/...` は 404 `{"ok":false,"err":"not in the open project's plugin set"}`、
  WebSocket は受けない、`/api/health` と `/api/plugins` に出さない、タブ一覧と概要に出さない。開いていたタブが
  外れたら概要に戻る。
- 選択が無い (テストなど) ときは全部使う。

## API

| 経路 | 内容 |
|---|---|
| `GET /api/launcher/projects` | `open.plugins` に構成 `{curated, domain, wanted, enabled, missing, notes}` |
| `GET /api/launcher/domains` | `{domains: [{id, title, extends, plugins, source}], errors: [text]}` (今のファイルを読む) |

## テスト

`tests/studio/test_studio_domains.cpp`: ファイルの読み取りと拒否、フォルダの順と置き換え・同じフォルダの重複・
壊れたファイル、同梱の用途がすべて読めて解決できること、構成の各条件 (無し・知らない用途・extends と読み込み順・
プロフィールの追加と missing・循環と知らない親)、ホストの 404 / WebSocket / 一覧、開いているプロジェクトへの追従
(開くたびに 1 回だけ読む)、ランチャーの API。プロフィールの `plugins` は `test_studio_game_ops.cpp`。
