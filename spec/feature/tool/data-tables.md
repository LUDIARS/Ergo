# Ergo Studio: データテーブル {#SPEC-ergo-data-tables}

上位方針: [キュレーションとオーケストレーション](../../plan/2026-11-23-ergo-curation-and-data-tables.md) §3 / §4。

Ergo ファミリーのプラグインで調整したデータアセット (エフェクトのパラメータ、ルックの設定、バランス値など) を、
プラグインごとの**データテーブル**に持つ。プラグインはテーブルの形を宣言するだけで、Studio が読み込み・検証・編集・
版の保存と復元・動いているアプリとの比較を受け持つ (テーブルごとに画面を書かない)。

## 形の宣言 (`IPluginDataTable`)

`include/ergo/studio/host/data_table.h`。プラグインは `IPlugin::data_tables()` から返す (無ければ null)。
`tables()` は使うたびに読み直す (動いているゲームが出す変数から形を作るプラグインがあるため)。

| 項目 | 内容 |
|---|---|
| `id` | `<プラグイン>.<テーブル>`、`[a-z0-9_.-]` |
| `key` | キーの列名。文字列・必須・テーブル内で一意 |
| 列 `name` | `[A-Za-z0-9_.]` (データ自身のキー `emission.maxAlive` に合わせる)。キーと重ならない |
| 列 `type` | `number` / `integer` / `text` / `boolean` / `choice` |
| 列 `unit` / `min` / `max` | 単位と範囲 (数値だけ) |
| 列 `default` | 欠けたセルを埋める値 (自分の範囲に入っていること) |
| 列 `required` | 欠けていたら行ごと弾く |
| 列 `choices` | `choice` の選択肢 (空は宣言の誤り) |
| 列 `bind` | 動いているアプリ (ergo_bind) の変数名。`{key}` は行のキーに置き換わる (`balance.{key}.hp`)。`{key}` が無ければ全行が同じ変数と比べる |

形の誤り (`check_schema`) のあるテーブルと、別のプラグインと同じ id のテーブルは使わず、`tables` の health と一覧に理由を出す。

## 置き場と形式

- 形式は **JSON Lines** (1 行 1 オブジェクト)。CSV は持たない (未確定だった形式を 2026-12-13 に決定。型を失わず、行の追加・差分が読みやすい)。
  書くときはキーを先頭に、列は宣言順に並べる (差分が安定する)。
- 場所はプロフィールの `"tables": {"<table id>": "<root からのパス>"}`。無ければ `<studio home>/tables/<プロフィール名>/<id>.jsonl`。

## 検証

読み込み時に、形に合わない行は読み込まず、行番号・キー・列・理由を出す。

- JSON オブジェクトでない行、キーが無い・文字列でない、宣言に無い列、型違い、整数でない、範囲外、選択肢に無い、必須の欠け、
  前の行と同じキー。
- 欠けたセルは既定値で埋める。空行は飛ばす。
- 保存の本文 (配列) も同じ規則で調べ、1 行でも合わなければ何も書かずに 422 と理由を返す。

## 版

保存のたびに、新しい行を版として書いてからファイルを置き換える (一時ファイル経由)。

```
<ファイルのフォルダ>/.versions/<table id>/<yyyymmdd-hhmmss>-<slug>.jsonl
<ファイルのフォルダ>/.versions/<table id>/<yyyymmdd-hhmmss>-<slug>.meta.json   {table, name, note, created, rows}
```

版は書き換えない (tuning の版と同じ方式をテーブルに一般化したもの。リポジトリで追える)。復元は古い版の行を
今の形で調べ直してから「新しい版として保存し直す」ので、履歴は前にしか進まない。形が変わって合わなくなった版は 422 で断る。

## 動いているアプリとの比較

`bind` のある列のセルを、ergo_bind の変数の今の値 (`variable` プラグイン経由) と比べる:
`[{key, column, variable, table, live, same}]`。変数が今つながっていなければ `live` は null。

## `tables` プラグイン

開いたプロジェクトで使っているプラグイン ([domains.md](domains.md)) のテーブルを出す。

| 経路 | 内容 |
|---|---|
| `GET /tables/api/tables` | `{tables: [{id, title, plugin, file, rows, errors}], schema_errors}` |
| `GET /tables/api/table?id=` | `{schema, plugin, file, rows, errors}` |
| `POST /tables/api/table` | `{id, rows, name, note}` を調べて保存。合わなければ 422 `{errors}` |
| `GET /tables/api/versions?id=` | 版の一覧 (新しい順) |
| `GET /tables/api/version?id=&version=` | `{rows, errors, diff}` (diff は今のファイル → その版) |
| `POST /tables/api/restore` | `{id, version}` を新しい版として戻す |
| `GET /tables/api/live?id=` | `{cells}` (上の比較) |

変更系 (`POST`) は遠隔の口からは 403。タブ「データテーブル」(`tools/studio/views/tables_view.*`) は一覧・格子の編集
(列の単位と範囲を見出しに出す)・行の追加と削除・合わない行の一覧・保存・版の差分と復元・アプリとの違いを出す。

## 対応しているテーブル

| id | プラグイン | 行 | 列 |
|---|---|---|---|
| `particle.effects` | particle | 名前付きのエフェクト | ParticleEffectConfig の数値の項目 (範囲と既定値は `particle_schema` の値域と既定のエフェクト) |
| `lookdev.looks` | lookdev | 名前付きのルック | ゲームが今出している `look.<項目>` のうち float / double / int / bool (撮影・プリセットの変数と `look/Capture` を除く)。`bind` は変数そのもの |

外部 pack (C ABI) からのテーブルの宣言は、ABI に口が無いのでまだ受けない。

## テスト

`tests/studio/test_studio_tables.cpp` (形の検査、JSON Lines の読み取りと拒否の理由、書く順と往復、差分、アプリとの比較、
版の保存と一覧、プラグインの全経路・遠隔の口の 403・プロフィールに無いときの置き場、particle / lookdev のテーブル)、
`test_studio_views.cpp` (タブ: 一覧 → 開く → 行を足す → 保存)、`test_studio_game_ops.cpp` (プロフィールの `tables`)。
