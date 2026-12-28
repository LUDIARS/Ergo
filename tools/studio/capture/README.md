# Ergo Studio ランチャーの Vulkan キャプチャ

Linux で起動した Pictor シェル単体の試験用。既存の描画パスの終了後に
OverlayCapture で第5フレームを取得する。空のランチャー限定。
[取得契約](../../../spec/capture/ergo-studio-vulkan.json) は手動の試験入口を定義する。
Ex のサービス起動条件と公開設定は変えない。Ex/Cc からの起動や物理 GPU の検証は別途必要。

## 入手とビルド

正規 GitHub の LUDIARS/Ergo からレビュー対象の head SHA を取得し、専用の新しい作業領域で
そのコミットを checkout する。以下は Ergo のルートで実行する。既存作業ツリーやサービスを使わない。
同じ版を使う各環境で SHA を照合する。バイナリは PR に添付しない。

Debian 13 amd64、AVX2、GCC 14.2、CMake 3.31.10、Ninja 1.13.2、Python 3.13。
ホスト側に通常のビルドツール、OpenSSL 開発用ライブラリ、libvulkan1 1.4.309.0-1、
libllvm19 19.1.7、X11 のランタイム（libxfont2、xkbcomp、xauth を含む）、
FFmpeg と ffprobe 7.1.5-0+deb13u1 が必要。
パッケージと外部ソースは既存のアクセス権限で取得する。署名検証済みの Debian trixie
の索引を使う。該当版がなければ、承認済みの同版の保管先が必要。

```bash
set -eu
tools="$PWD/tools/studio/capture"
work=$(mktemp -d)
deps="$work/deps"
mkdir -p "$deps/deb"
while read -r name sha; do
    git clone --no-checkout "https://github.com/LUDIARS/$name.git" "$deps/$name"
    git -C "$deps/$name" checkout --detach "$sha"
done < "$tools/sources.lock"
while read -r name version digest; do
    (cd "$deps/deb" && apt-get download "$name=$version")
done < "$tools/debian.lock"
bash "$tools/prepare.sh" "$deps"
bash "$tools/build.sh" "$deps" "$work/build"
```

prepare.sh は各 deb の SHA-256 を照合してローカル展開する。システムへのインストールは行わない。
build.sh は4つの Git 版を確認し、専用の CMake 設定で実シェルと回帰試験をビルドする。
出力は studio-capture.tar.gz。実行ファイルの RUNPATH は `$ORIGIN/lib`。
GLFW とライセンス、シェーダー、domains、SDK、取得契約、依存ロック、検査用 SHA256SUMS を含む。
ホストおよび外部 sysroot の依存は含まない。配布前に承認された版のアーカイブ SHA-256 と
バイト数を照合する。ツールチェーンなどの違いで一致しない場合は同一バイナリとして扱わない。

## 再配置後の1件試験

```bash
mkdir "$work/moved"
tar -C "$work/moved" -xzf "$work/build/studio-capture.tar.gz"
pkg="$work/moved/studio-capture"
(cd "$pkg" && sha256sum --quiet -c SHA256SUMS)
python3 "$pkg/capture.py" "$deps/sysroot" "$work/result"
```

外部 sysroot から Mesa Lavapipe、Xvfb、IPA ゴシックを使用する。
認証付きの Xvfb は TCP 無効。作業ディレクトリと HOME は実行ごとに新規作成する。
SIGINT、SIGTERM、SIGHUP とタイムアウトで自分の子のみ終了して wait する。
強制停止に備えてランナー側でも子プロセスを回収できる構成を使う。

実アプリの入口は `ergo_studio --capture-vulkan-rgba`。サーバーやプロジェクトとの併用は拒否する。
app.log のデバイス名・型・時刻、frame.rgba のサイズ、probe.json、PNG 復号時の全バイト一致、
studio-vulkan.png の目視と終了後の残存を確認する。色は Pictor が選択する sRGB のスワップチェーンに基づく。
音声なし。ランナーは llvmpipe（CPU、deviceType 4）のみを受け入れる。
