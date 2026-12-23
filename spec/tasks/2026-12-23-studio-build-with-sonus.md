---
task: studio-build-with-sonus
project: Eg
kind: 実装
created: 2026-12-23
memory_links: []
---

# Excubitor から起動する Studio でサウンドのタブを使えるようにする

## 背景

Studio の `sonus` プラグイン (タブ「サウンド」、[`../feature/tool/sonus.md`](../feature/tool/sonus.md)) は、Sonus を取り込んだビルドでだけ作られる
(`ERGO_WITH_SONUS=ON` か `ERGO_AUDIO_BACKEND=sonus`、どちらも `ERGO_SONUS_DIR` が要る)。
LUDIARS の環境では Studio を Excubitor のサービス `ergo-studio`・`ergo-studio-remote` から起動するが、
`excubitor.catalog.yaml` のビルドの指定は Sonus を取り込んでいない。そのため、Sonus を直接使うゲームのライブリンクに Studio からつなげない。

## やること

1. `excubitor.catalog.yaml` の `ergo-studio` と `ergo-studio-remote` の `build_command` に、Sonus の取り込みを足す
   (`-DERGO_WITH_SONUS=ON -DERGO_SONUS_DIR=${ARS_ROOT}/Sonus`)。ファイル冒頭の説明のコメントに、Sonus の checkout が要ることを 1 行足す。
2. 文書を合わせる: `spec/setup/run-tools-ergo.md` (Excubitor 経由のビルドに Sonus が入ること、隣に Sonus の checkout が要ること)、
   `spec/feature/tool/sonus.md` の「置き場所」(Excubitor のカタログのビルドは Sonus を取り込む、と 1 文)。
3. ゲームがつながっていないときの動きをコードで確かめ、文書に無ければ `sonus.md` に書く:
   接続先 (既定 `127.0.0.1:27460`) に誰もいないとき、プラグインは再接続を続けるだけで、Studio の起動・他のタブ・`/api/health` の全体の結果を悪くしないこと。
   悪くする作りだったら、設定を足す前に止めて報告する。

## 受け入れ条件

- B-1 2 つのサービスの `build_command` が同じ Sonus の指定を持つ。ほかの指定 (Pictor・Odeum・Tela・Portus・`ERGO_STUDIO_REQUIRE_WEB`) は変わらない。
- B-2 Sonus を取り込んだ構成で `ergo_studio` のコンパイルとリンクが通る。確かめるときは `build/` を使わず、別のビルド用フォルダで行う
  (`build/` は動いている Studio が使っている)。コンパイラは clang (Windows は `clang-cl` + Ninja)。確かめられなかった範囲は PR に書く。
- B-3 `ERGO_SONUS_PROJECT` を渡さないとき、サウンドのタブはプロファイラだけが動き、ミキサーにバスが出ない (今の仕様どおり)。この変更で既定の env は足さない。
- B-4 ゲームがつながっていないときの動きが「やること 3」のとおりで、文書に書かれている。
- B-5 Sonus のリポを変更しない。Studio のコードを変更しない (文書とカタログだけ。3 で不具合が見つかったら報告して止まる)。

## 範囲の外

- Studio の起動し直し・反映 (Excubitor の deploy)。マージのあと、作業の持ち主が Excubitor を通して行う。
- `ergo_audio` のバックエンドを Sonus に変えること。
- ビルドに使うコンパイラや生成器の変更。
