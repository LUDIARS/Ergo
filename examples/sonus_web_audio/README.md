# sonus_web_audio — ergo_audio (Sonus) をブラウザで鳴らす例

`ergo_audio` の Sonus バックエンドを Emscripten で作り、ブラウザの Web Audio で音を出す最小の例。
仕様は [`spec/module/audio_sonus.md`](../../spec/module/audio_sonus.md) の「ブラウザ (Emscripten)」。

## ビルド

```bash
emcmake cmake -S . -B build-web -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DERGO_AUDIO_BACKEND=sonus -DERGO_SONUS_DIR=<Sonus のチェックアウト (D-220 を含む)> \
  -DCMAKE_CXX_FLAGS=-pthread -DCMAKE_C_FLAGS=-pthread \
  -DERGO_BUILD_EXAMPLES=ON -DERGO_BUILD_TESTS=OFF -DERGO_BUILD_STUDIO=OFF
cmake --build build-web --target ergo_example_sonus_web_audio
node examples/sonus_web_audio/verify_web_build.mjs build-web/examples/sonus_web_audio
```

Sonus の opus サブモジュールを取得していないチェックアウトでは `-DSND_CODEC_OPUS=OFF` を足す。

出来るもの: `ergo_example_sonus_web_audio.html` / `.js` / `.wasm`。`verify_web_build.mjs` は
wasm が妥当なこと、Web Audio の出力 (AudioWorkletNode・audioWorklet.addModule・SharedArrayBuffer) と
pthread プールが入っていることを確かめる (契約 C-22)。音は出さない。

## 動かす

- ページを cross-origin isolated で配る: `Cross-Origin-Opener-Policy: same-origin` と
  `Cross-Origin-Embedder-Policy: require-corp`。無いと SharedArrayBuffer が使えず起動しない。
- ページをクリック (キー・タッチでも可) すると `resume_web_audio()` で音が開き、440 Hz の短い音が鳴る。
  コンソールに `web_audio_running() = true` が出る。

## ゲーム側でやること

```cpp
#include "ergo/audio/audio_engine.h"
#include "ergo/audio/sonus_options.h"
#include "ergo/audio/sonus_web.h"

// 起動時 (ページのメインスレッド)
ergo::audio::sonus::configure({});                 // Output::Platform = ブラウザでは Web Audio
ergo::audio::Engine::instance().initialize();

// 自分の入力処理の中 (クリック・キー・タッチのハンドラ)
ergo::audio::sonus::resume_web_audio();

// 毎フレーム (emscripten_set_main_loop のコールバック)
ergo::audio::Engine::instance().update();
```
