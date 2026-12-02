# Sonus 渋谷デモリール

出典は国土交通省 [Project PLATEAU](https://www.mlit.go.jp/plateau/) の渋谷区 2025 年データです。建物 LOD2 と道路 LOD3 を外部ディレクトリから読み込みます。場面と音の詳細は [仕様書](../../spec/examples/sonus-shibuya-reel.md) を参照してください。

Windows の MSVC 14.52、Vulkan SDK、Node.js 22 以上、Blender の glTF/Draco 入出力、Figmentum、ffmpeg の libx264・AAC・drawtext を使います。ビルド時に Sonus の MSVC 対応チェックアウト、Pictor、Lorica のパスを指定します。

```powershell
cmake -S . -B $build -G 'Visual Studio 18 2026' -A x64 `
  -DERGO_BUILD_EXAMPLES=ON -DERGO_BUILD_STUDIO=OFF `
  -DERGO_AUDIO_BACKEND=sonus "-DERGO_SONUS_DIR=$sonus" -DSND_CODEC_OPUS=OFF `
  -DSND_LIVELINK=OFF -DERGO_PACKAGES=pictor "-DERGO_PACKAGE_SOURCE_DIR_PICTOR=$pictor" `
  -DPICTOR_ENABLE_SHARC_VULKAN=ON "-DERGO_REEL_LORICA_INCLUDE_DIR=$lorica/include"
cmake --build $build --config Release --target ergo_example_shibuya_audio ergo_example_shibuya_video
```

ビルド後は次の1コマンドで街を変換し、オリジナル音源を生成して、映像と音を合成します。`$city` と既存の `$cache` はリポジトリの外を指定してください。

```powershell
node examples/sonus_shibuya_reel/record_reel.mjs --city $city --cache $cache `
  --bin "$build/examples/sonus_shibuya_reel/Release" `
  --sonus-build "$build/_sonus/buildtool/Release/sonus-build.exe" `
  --blender $blender --figmentum $figmentum --output shibuya.mp4 --sheet scenes.png
```

既定は 1920×1080、60 fps、144 秒です。`--sheet` を指定すると、各場面の開始 8 秒後を抽出した 3 列×2 行の PNG も出力します。試写では `--start` と `--frames` をフレーム数で指定します。`--width` と `--height` は偶数、`--fps` は 1〜120 です。既定の録画は一時 RGB ファイルに約 54 GB を使います。MP4 と PNG は外部キャッシュに残り、一時ファイルは処理終了時に削除します。

納品先の空きが足りない場合は、別ボリュームのリポジトリ外ディレクトリを `$cache` に指定できます。録画完了後に MP4 と PNG を納品先へ移し、下の検査には納品先のファイルを渡してください。

```powershell
ctest --test-dir $build -C Release -R '^(example_shibuya_audio|example_shibuya_city|test_ergo_audio_sonus)$' --output-on-failure
node examples/sonus_shibuya_reel/verify_reel.mjs production "$cache/shibuya.mp4" "$cache/scenes.png"
```

音声テストは GPU や音声デバイスなしで実行できます。再生成した PCM のバイト一致、長さ、非無音、場面の境界を確認します。街のテストは小さなテストデータで写真と UV の対応、および破損タイルの拒否を確認します。本番ファイルの検査には ffprobe を使います。
