# Ergo Studio: インテーク (点検とひな形の生成) {#SPEC-ergo-intake}

上位方針: [様式の判定と Gen5 データの生成](../../plan/2026-11-23-studio-gen5-intake.md) §2〜§4、
[プラグインの索引](../../plan/2026-11-23-ergo-plugin-registry.md) 段 4 (プロフィールの `plugins` からの導入)。
用途の定義は [domains.md](domains.md)。

インテークは、開いたプロジェクトのリポジトリに **その用途が要るもの** が揃っているかを読み取りだけで確かめ、
決まった形で作れるもの (ひな形) だけを確認のうえで書く。Studio はプロジェクトのビルド一式を持たず、書き換えない。

## 点検の項目 (データ)

項目は用途ファイルの `"intake"` 配列に置く。Ergo のコードに項目ごとの分岐は書かない。

```json
{
  "id": "studio-profile",
  "title": "Studio プロフィール",
  "any_of": ["tools/studio_pack/{slug}.studio.json", "tools/studio_pack"],
  "styles": ["cpp-ludiars", "unity"],
  "make": "template",
  "how": "",
  "files": [{"path": "tools/studio_pack/{slug}.studio.json", "text": "..."}]
}
```

- `id`: `[a-z0-9_-]`、64 文字まで。1 つの用途に同じ id が 2 つあれば 2 つ目を使わない。
- `any_of`: プロジェクトの root からの相対パス (`/` 区切り)。どれか 1 つがあれば「ある」。`..`・絶対パス・
  ドライブ・`\` は受け付けない。空にできるのは `make` が `ai` / `external` のときだけ (下の「他のサービス」)。
- `styles` (省略可): この様式のプロジェクトだけで点検する ([project_style.h](../../../include/ergo/studio/project/project_style.h) の名前)。
  ほかの様式では「この様式では不要」。
- `make`: 足りないときの作り方。`template` = Studio が `files` を書く。`ai` = AI に依頼する (Cc 経由)。
  `external` = 他のサービスの手順 (Revisor の登録など)。`how` に誰がどう作るかを書く。
- `files` (`template` で必須): 書くファイル。`path` と `text` の `{name}` はプロジェクト名、`{slug}` はそれを
  ファイル名にしたもの (英小文字・数字・`-`・`_`)、`{style}` は様式。`any_of` の `{...}` も同じく埋める。

用途は `extends` の親から順にたどり (domains.md と同じ順)、子の用途に同じ id があれば親の項目を置き換える。
読めない項目は飛ばして理由をエラーに出す。

同梱の項目: `game` に Gen5 の一式 (Studio プロフィール、Excubitor の catalog / bootstrap、Praesidium、Augur、
アセット生成の仕様、遠隔操作の口、Revisor、Ingenium の試遊データ、Commentarii、Cc の登録)、`cglive` に
プロフィールとアセット生成の仕様。`base` / `lesson` は項目なし。ひな形は空の形だけ (ゲームの名前や仕様を入れない)。

## 状態

| 状態 | 意味 |
|---|---|
| `present` (ある) | `any_of` のどれかがある (`found` にそのパス) |
| `creatable` (作れる) | 無く、`make` = `template` |
| `missing` (足りない) | 無く、`make` = `ai` / `external` |
| `elsewhere` (他のサービス) | `any_of` が空: 他のサービスに置くもので、ここでは確かめない。`how` を出す |
| `not_applicable` (この様式では不要) | `styles` に今の様式が無い |

点検 (`inspect_intake`) と書くファイルの組み立て (`intake_files`) は純粋関数で、`FileProbe` 越しにだけ見る。

## 書く

- 書くのは「作れる」項目の `files` のうち、まだ無いものだけ。**既存のファイルは置き換えない** (書く直前にも確かめる)。
  フォルダは作る。root の外に出るパスは書かずにエラーにする。
- 書いた先はプロジェクトの作業ツリー。コミットはしない。ブランチを切って PR で入れるのはプロジェクトの手順
  (git タブ、Revisor local PR)。main に直接入れない。
- 手元の口 (loopback) からだけ書ける。遠隔の口では断る (`remote_scope.cpp`)。プレビューは読み取りなので遠隔でも出せる。

## 未導入のプラグイン

開いたプロジェクトの構成 (`plan_plugins`) で `missing` になったプラグインを、プロフィールの `plugins` に書いた
取得元 (`{"id": ..., "source": "LUDIARS/Repo:subdir@<sha>"}`) と一緒に出す。導入は既存の口
(`POST /studio/api/plugins/preview {source}` → `/install {token}`、署名済み索引の確認を含む) で行い、
インテークは自分で取ってこない。取得元が無いものは「手で導入する」と出す。

## 画面と API

- ランチャーの行の「インテーク」で、その行の用途の項目を状態つきで並べる。手元の画面では「作るファイルを見る」
  (パスと中身) と「足りない分を作る」。行が開いているプロジェクトなら未導入のプラグインと取得元も出す。
- `GET /api/launcher/intake` → `{name, root, style, domain, items: [{id, title, domain, state, found, make, how, files}],
  plugins: [{id, source}], errors}` (開いていなければ 409)
- `POST /api/launcher/intake/preview {ids?}` → `{files: [{path, text}], errors}` (書かない。`ids` 省略で作れる項目すべて)
- `POST /api/launcher/intake/create {ids?}` → `{ok, written: [path], errors}` (loopback のみ)

## 次段 (この版でしないこと)

- `ai` / `external` の依頼の自動化 (Cc への委託、Revisor の登録手順の呼び出し)。Cc にプロジェクト登録の API が
  あるか未確定 (計画書「未確定」)。
- 書いたファイルのブランチ作成と PR 提出を Studio から行う。
- Unity 様式の遠隔操作の口のパッケージ (Custos の Unity 版の有無が未確定)。
