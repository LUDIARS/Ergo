# scene_editor plugin — シーンツリー + インスペクタ + パッチ中継

## 概要

Ergo 統合開発者ツール (`ergo_studio`、 `tools/studio`) の組み込みプラグインの 1 つ。
エンジン (ホストアプリ) が publish した `ergo_scene` のシーンを Studio のタブに
シーンツリーとして表示し、 選んだアクターのフィールドをインスペクタで編集
する。 編集はフィールド単位の `patch` として **シーンを publish した
エンジンにだけ**中継され、 エンジンが適用して publish し直した結果が UI に
戻る。 UI は自分のコピーを書き換えないので、 表示は常にエンジンの実際の
状態になる (エンジンが拒否した編集は元の値に戻る)。

リポジトリ内のエンジン側クライアントは `ergo_scene_link`
(`include/ergo/scene/editor_link.h`、 [`spec/feature/module/scene.md`](../module/scene.md))。
ホストはソケットや JSON のコードを書かずに接続できる。

## 設置場所

- 実装: `tools/studio/plugins/scene_editor/`
  - `scene_editor_plugin.{h,cpp}` — プラグイン本体 (HTTP ルート + WS 中継)。
    タブ用の in-process API (`scenes()` / `patch()` / `revision()`) も持つ
  - `scene_info.{h,cpp}` — wire protocol の型 (`SceneInfo`)
  - `parse_scene.{h,cpp}` — エンジンの `Scene::to_json()` → UI 用 `SceneInfo` 変換 (純関数)
- 登録: `tools/studio/builtin_plugins.cpp`
- テスト: `tests/studio/test_studio_scene_editor.cpp` (ctest)
- 旧 `tools/ergo/src/plugins/scene_editor/` (TypeScript + ブラウザ UI) は 2026-11-06 に削除

## URL

| URL | 役割 |
|---|---|
| (Studio の `scene_editor` タブ) | UI |
| `http://localhost:5170/scene_editor/api/scenes` | 現在保持しているシーン (`SceneInfo[]`) |
| `http://localhost:5170/scene_editor/api/health` | プラグインヘルス (`scenes` / `clients`) |
| `ws://localhost:5170/scene_editor/ws` | エンジン / UI 共通の WS 入口 |

## プロトコル (WS)

すべて JSON テキストフレーム。 接続の役割は最初の `hello` で決まり、
`hello` を送っていない接続のフレームは無視する。

### エンジン → サーバ

```json
{ "op": "hello", "role": "engine", "app": "lookdev" }
```

```json
{ "op": "scene", "id": "stage_01", "json": "<Scene::to_json() のテキスト>" }
```

```json
{ "op": "scene_remove", "id": "stage_01" }
```

- `scene` は全体スナップショット。 同じ id を再送すると置き換える。
  `id` (フレーム側) がシーンのキーで、 UI のパッチもこの id で届く
- `json` が JSON として読めないフレームは無視する

### UI → サーバ

```json
{ "op": "hello", "role": "ui" }
```

```json
{ "op": "patch", "scene_id": "stage_01", "actor_id": "crate",
  "field": "transform.pos", "value": [1, 2, 3] }
```

構造の編集 (所有エンジンへ中継。エンジンが適用して publish し直す):

```json
{ "op": "actor_add", "scene_id": "stage_01", "actor_id": "lamp",
  "actor": { "name": "Lamp", "type": "Actor", "parent": "crate" } }
{ "op": "actor_remove", "scene_id": "stage_01", "actor_id": "lamp" }
{ "op": "actor_duplicate", "scene_id": "stage_01", "actor_id": "crate", "new_id": "crate_copy" }
{ "op": "save", "scene_id": "stage_01" }
```

- `actor_add`: id が使われている・親がシーンに無いときは拒否 (publish し直すだけ)
- `actor_remove`: 子はルートに移る
- `actor_duplicate`: そのアクター自身のフィールドだけを複製し (子は複製しない)、元の直後に置く。
  名前に " copy" を付ける
- `save`: エンジンがホストの決めたファイル (`EditorLink::set_scene_file`) に書く。エディタは
  パスを送らない

### サーバ → UI

```json
{ "op": "scenes", "scenes": [ <SceneInfo>, ... ] }
```
(`hello` 直後のスナップショット)

```json
{ "op": "scene_update", "scene": <SceneInfo> }
```

```json
{ "op": "scene_removed", "id": "stage_01" }
```

```json
{ "op": "saved", "id": "stage_01", "ok": false, "error": "..." }
```
(保存の結果。エンジンから届いたものを中継する。シーンの所有エンジン以外からの `saved` は捨てる)

`SceneInfo` は `scene_info.h` の型。 アクターごとに `id` / `name` / `type` /
`parent` (ルートは `""`) / `transform` (`pos` / `rot` = `[x, y, z, w]` /
`scale`) / `visual` / `instanceOf` / `overrides` / `vars` / `components` を
持つ。 `vars[].value`・`overrides[].value`・`components[].props` の値は
**JSON テキスト** (UI はこれを JSON として編集して送り返す)。

### サーバ → エンジン

UI の `patch` と構造の編集を、 `scene_id` のシーンを publish したエンジン接続にだけ
転送する。 該当シーンが無ければ捨てる。

## フィールドパス

エンジンは `Scene::apply_patch` で適用する。 受け付けるパス:

| field | value | UI での編集 |
|---|---|---|
| `name` / `type` | 文字列 | テキスト |
| `parent` | アクター id、 `""` で親を外す | テキスト |
| `visual.kind` / `visual.ref` / `visual.material` | 文字列 | テキスト |
| `transform.pos` / `transform.scale` | `[x, y, z]` (各成分は float の範囲内: 絶対値 ≤ FLT_MAX) | 数値 3 つ |
| `transform.rot` | クォータニオン `[x, y, z, w]` | オイラー角 (度) 3 つ。 送信時にクォータニオンへ変換 |
| `vars/<name>/value` | 任意の JSON | JSON テキスト (文字列は引用符付き) |

- オイラー角は X → Y → Z の順にワールド軸まわりに回す (`q = qz · qy · qx`)
- エンジンは回転を正規化して格納する。 parent は同じシーンに存在し、 自分
  自身でも子孫でもないこと
- 旧形式の `transform.rot.xyz` (オイラー xyz) は受け付けない。 それ以外の
  未知パス・型違い・float の範囲を超える数値 (`1e39` など) ・double で
  表せない数値 (`1e400` など) も拒否され、 エンジンが変更前のシーンを
  publish し直す

## タブ (`tools/studio/views/scene_editor_view.cpp`)

- シーンの一覧 (エンジン名とアクター数)、選んだシーンのアクターの木 (子は字下げ)。
- 選んだアクターの 名前 / 親 / 位置 / 拡大 の欄と「反映」(4 つのパッチ。位置と拡大は数を 3 つ)。
  欄は選び直したときだけ埋め直すので、編集中にエンジンが publish し直しても上書きされない。
- 「追加」(新しい id と名前、選んでいるアクターの子にする。使われている id はその場で断る)、
  「複製」(`<id>_copy`、`_copy2`… の空いている id)、「削除」、シーンの「保存」(手元の画面だけ) と結果。

## ライフサイクル

1. エンジンが接続して `hello` (role `engine`) を送り、 続けて publish 済みの
   全シーンを `scene` で送る。 `ergo_scene_link` は **接続が確立するたびに**
   これを自動で行うので、 `ergo_studio` を再起動してもホスト側の作業は不要
2. UI が接続して `hello` (role `ui`) を送ると、 保持中の全シーンを `scenes`
   で受け取る。 以後 `scene_update` / `scene_removed` を受け取る
3. UI の `patch` は所有エンジンへ転送される。 `ergo_scene_link` はそれを
   キューに積み、 ホストが `poll()` したときにメインスレッドで適用し、
   触れたシーンを publish し直す (拒否された場合も)。 その `scene` が
   `scene_update` として UI に届く
4. エンジン接続が閉じると、 その接続が publish したシーンをすべて削除し、
   UI に `scene_removed` を送る

## 既知の制限

- ギズモは未対応 (位置・拡大は数の欄で入れる)。回転は Studio のタブでは編集しない
  (`transform.rot` のパッチ自体は受け付ける)
- シーンカメラからの映像を表示する。カメラとポストプロセスの編集は未対応
- 同じシーン id を 2 つのエンジンが publish すると、 後から送った方が所有者
  になる

### シーンカメラの軽量表示（Web）

ホストは編集用メッシュの頂点を親階層まで適用したワールド座標に変換し、三頂点一組で `set_editor_preview_mesh(actor, vertices)` に渡す。形状やカメラを編集したときは `EditorLink::publish(scene)` で再配信する。空の頂点列はその Actor のプレビューを削除する。ホストはゲームモデルから編集用の詳細度を選ぶ。Web 側の描画上限は一シーン当たり三十万頂点。

既存のシーンスナップショットに `cameraMatrices`（列優先のビュー行列とアスペクト比 1 の射影行列）を添える。Studio は既存の同一オリジンのシーン配信から受け取る。`/web/` のゲーム画面でシーンを選ぶと、WebGL 2 が深度テスト付きで形状を描画する。ライトの強さを動かすと GPU の均一変数だけを書き換える。ゲーム時間を進めず、シーンを再配信する必要もない。実シェーダの結果はホストの描画経路で別に確認する。

### Praeforma とシーンビューの同期

Pf がシーン名、シーンの説明、関連仕様の正本を持つ。ゲームは編集用形状、カメラ、実行状態を配信する。Web 版とネイティブ版は同じ Studio API から Pf のシーン一覧と仕様を読み込む。ゲームが未接続でも、Pf のシーンを選び、仕様の版、本文、受け入れ条件を確認できる。

開くゲームの Studio プロフィールに対象プロジェクトの `praeformaProjectId` を指定する。ゲームが配信するシーン ID が Pf の layout ID と異なる場合だけ、次のように対応を宣言する。

```json
{
  "praeformaProjectId": "<Pf project ID>",
  "praeformaScenes": {
    "sample-game": { "lobby": "<Pf layout ID>" }
  }
}
```

Studio は Excubitor の topology で Praeforma の接続先を解決し、選択中のプロジェクトの `scene-map` と `specs/{id}` を GET する。資格情報の転送や Pf への書き込みは行わない。シーンビューを開いている間は約 30 秒ごとに更新し、手動更新もできる。プロジェクト未設定、Pf の通信エラー、シーンが空、ゲーム未接続はそれぞれ画面に表示する。
