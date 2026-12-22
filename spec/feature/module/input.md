# Input モジュール定義

## 概要

マウス / キーボード / ゲームパッド / 汎用 USB HID を **同一 API** でアプリに
供給する統一入力レイヤ。デバイスタイプごとに個別クラスを持ちつつ、
`InputSystem` が寿命・ポーリング・イベント通知を取りまとめる。

デバイスは **テスト優先** の設計で、外部 OS API を踏まずに
`inject*()` API からイベントを注入できる。ポーリングは OS 依存の実装を
後から差し込む前提 (現状 `poll()` は空実装で inject 経由のみ動作)。

状態は **ダブルバッファ** で保持し、`beginFrame()` で `poll()` → `swap` を
走らせる。これによりフレーム内では読み出しが安定し、`isButtonPressed`
(立ち上がり) / `isButtonReleased` (立ち下がり) を正しく判定できる。

## カテゴリ

システム

## 所属ドメイン

入力 / プラットフォーム抽象

## 必要なデータ

- デバイスごとの現在状態 (ボタンマスク、軸、ポインタ位置、スクロール、HID report)
- 前フレームの状態 (edge 検出用)
- 接続状態 (`connected` フラグ)
- USB HID 用: 任意数の軸・ボタンマップ、生 report バイト列、HID descriptor
- フレーム共通イベントバッファ (`InputBuffer`) と Observer 購読者
- `InputConfig` (ポーリング間隔、スレッドモード、バッファ容量、各デバイス有効/無効)

## 依存

- C++17 標準ライブラリ (`<atomic>`, `<chrono>`, `<functional>`, `<memory>`, `<mutex>`, `<thread>`, `<unordered_map>`)
- Threads (std::thread — `PollingThread` 使用時のみ)
- (将来) OS ネイティブ入力 API (Windows Raw Input / evdev / HID API 等)
- (テスト) GoogleTest 互換 mini-gtest
- 他 Ergo モジュールへの依存なし (`ergo_log` にもリンクしない。下記「キー入力のログ」)

## 変数

- `InputSystem::mouse_` / `keyboard_` / `gamepad_` / `usb_` — std::unique_ptr で所有
- `InputSystem::pollingThread_` — `ThreadMode::Independent` 時に起動
- 各デバイス内部:
  - `devices_[kMaxDevices]` 配列 (複数デバイス同時接続を想定; マウスは通常 1 だが拡張可)
  - `DoubleBuffer<State>` 現在/裏面バッファ
  - 前フレーム state (`prevState`) — edge 判定用
  - `InputBuffer inputBuffer_` / `Observer observer_`
- `connectionCallbacks_` — 接続/切断通知の購読リスト
- `InputSystem::blockRegistry_` — 生きている遮断の要求 (`BlockRegistry`、`BlockToken` と共有)
- 各デバイスの遮断用: `BlockGate gate_` (フレーム境界で切り替わる遮断状態)、
  `visible` (このフレームにゲームが読む状態)、`HeldSuppression held` (遮断が外れた時点で押されたままの物)

## 作業

### 入力

- ホストからの `initialize(config)` / `shutdown()`
- 毎フレームの `beginFrame()` / `endFrame()`
- OS から届く低レベル入力 (将来 `poll()` 経由; 現状は inject のみ)
- テストから: `injectButtonState`, `injectPosition`, `injectScroll`,
  `injectAxis`, `injectRawReport`, `injectDescriptor`, `injectButton`
- 接続/切断通知: `notifyDeviceConnected` / `notifyDeviceDisconnected`
- 購読: `onDeviceConnection`, `observer().subscribe(...)`
- 遮断の要求: `requestBlock(reason)` (下記「ゲームへの入力の遮断」)

### 出力

- 問い合わせ API:
  - Mouse: `isButtonDown/Pressed/Released`, `cursorPosition`, `moveDelta`, `scrollDelta`
  - Keyboard: 同上 + `KeyCode` ベース API, modifiers
  - Gamepad: ボタン判定 + `leftStick`/`rightStick`/`leftTrigger`/`rightTrigger`,
    `batteryLevel`, `isWireless`, `setVibration`
  - USB: `rawReport`, `axisValue(axis)`, `buttonState(button)`, `descriptor()`
- `InputEvent` 通知 (Press / Release / Axis / Move / Scroll / Connect / Disconnect)
- `Observer::notify` 経由の同期コールバック
- `InputBuffer` に積まれる時系列イベント列 (FrameSync / Immediate)

### キー入力のログ

`ergo_input` 自身はキー入力をログに出さない。以前は `KeyboardDevice` が
押下 / 解放のたびに `ERGO_LOG_INFO("[input] key down: ...")` を出していたが、
既定レベル (Info) で毎キー 1 行が標準出力に出るうえ、`ergo_input` → `ergo_log`
のモジュール間依存 (`ERGO_BUILD_LOG=OFF` でリンクが壊れる) になっていたため
外した。ログが要るホストは `observer()` を購読して自分で出す:

```cpp
using ergo::input::EventType;
keyboard.observer().subscribe([](const ergo::input::InputEvent& ev) {
    if (ev.eventType != EventType::Press && ev.eventType != EventType::Release) return;
    ERGO_LOG_INFO("[input] key %s: code=%u (dev=%u)", ev.eventType == EventType::Press ? "down" : "up",
                  static_cast<unsigned>(ev.code), static_cast<unsigned>(ev.deviceIndex));
});
```

`ergo_log` へのリンクはホストが自分で張る (`target_link_libraries(mygame PRIVATE
Ergo::input Ergo::log)`)。

### ゲームへの入力の遮断

ライブレビューの赤入れモード (Praeforma `spec/plan/2026-12-22-live-review.md` §5.5、D14) のあいだ、
ゲームへの入力を全部止めるための受け口。ワールド時間の停止の要求 (`world_time.md`) と同じ形で、
要求元が複数あっても互いを外さない。

```cpp
namespace ergo::input {
class BlockToken { /* move-only。破棄または release() で要求を外す。InputSystem より長生きしてよい */ };
class InputSystem {
public:
    [[nodiscard]] BlockToken requestBlock(std::string_view reason);  // 1 件でも生きていれば遮断。reason は診断用 (64 バイトまで)
    bool isBlocked() const;                 // このフレームの遮断状態 (直近の beginFrame の時点)
    std::size_t blockRequestCount() const;  // 今生きている要求の数 (beginFrame までは isBlocked と食い違ってよい)
};
}
```

名前は設計 §5.5 の `request_block` / `is_blocked` から、`ergo_input` の既存の書き方 (camelCase) に合わせて変えた。
各デバイスにも `setBlocked(bool)` / `isBlocked()` があり、`InputSystem::beginFrame()` が要求の有無を流し込む
(デバイス単体で使うときは自分で呼ぶ。効くのは次の `swapBuffers()`)。

- **EG-IN-1 (中立)**: 遮断中、`InputSystem` から読める状態は中立になる。ボタンとキーは押されていない
  (`isXxxDown` / `Pressed` / `Released` は偽、modifiers は None、`keyHoldDuration` は 0)、軸・スティック・トリガーは 0、
  マウスの移動量とホイールは 0 (カーソル位置は遮断に入る直前の値のまま)、文字入力は空、USB の raw report は空。
  イベントのバッファ (`InputBuffer`) と observer には何も届かない (文字入力・軸のイベントも)。
  機器の読み取り (`poll`) と `swapBuffers` は続ける。
- **EG-IN-2 (入るとき)**: 遮断に入ったフレームで、ゲームが押されていると見ていたボタンとキーは
  「離した」として 1 回だけ届く (`isXxxReleased` が真、Release のイベントが 1 件)。
  ゲームパッドの振動は止め、遮断中の `setVibration` は無視する。遮断前に溜まった文字入力は捨てる。
- **EG-IN-3 (出るとき)**: 遮断が外れた時点で押されているボタンとキーは、一度離されるまで「押されていない」のまま。
  その間「押した」のイベントは作らず、離したときの Release のイベントも出さない (ゲームは押したのを見ていないため)。
  離した後にもう一度押せば普通に届く。
- **EG-IN-4 (独立)**: 遮断の要求は何件でも取れ、自分の分を離しても他の要求が残っていれば遮断は続く。
  `release()` は冪等。何も要求しなければ、今までと同じ結果になる。
- **EG-IN-5 (無効版)**: 無効版 (`ergo_input_dummy`、`src/input/input_system_dummy.cpp`) にも
  `dummy::requestBlock(InputSystem&, reason)` (何も持たない token を返す) と `dummy::isBlocked(const InputSystem&)` (常に偽) を置く。
- **スレッド**: 遮断の切り替えが効くのは `beginFrame()` (各デバイスの `swapBuffers()`) の境だけ。
  `ThreadMode::Independent` でも、フレームの途中で読める状態は変わらない。`requestBlock` / `release` はどのスレッドから呼んでもよい。
- 機器の接続 / 切断の通知 (`onDeviceConnection`) は遮断中も届く。
- 遮断の対象は `InputSystem` を通る入力だけ。窓の操作や、ホストが `ergo_input` を通さずに読む入力は対象外
  (ライブレビュー側の `IInputGate` の実装 `ergo_live_review_input` は別の PR)。

### タスク

- `initialize` 時に `InputConfig` に従って各デバイスを生成。`Independent` モード
  なら `PollingThread` を起動し、設定済みのデバイスを周期的に `poll`。
- `beginFrame` で各デバイスの `poll()` → `setBlocked(要求の有無)` → `swapBuffers()` を順に実行。
- 各デバイスはボタンマスクの差分から edge イベントを生成し、`InputBuffer` に
  push + `Observer` に notify。
- 接続状態は `setConnected(bool)` で変化させ、`notifyDeviceConnected` /
  `notifyDeviceDisconnected` でホストに通知。
- `shutdown` ですべてのデバイスを解放し、`PollingThread` を停止する。

### プラットフォーム別タスク

- **Windows / Linux / macOS**: 現状 `poll()` は no-op。利用側が OS ネイティブ
  API を叩いて `inject*` 系で状態を供給する形で統合する想定 (Win32 Raw Input、
  evdev、IOKit など)。将来的にデバイスクラス内部へ取り込む。
- **WebGL**: 対象外 (ブラウザ側の DOM イベントを別レイヤで捌く)。

## テスト

- `DoubleBuffer` の書き込み/スワップ/読み出し不変条件
- `InputBuffer` 容量超過時の FIFO 挙動 (固定 capacity、古いイベント破棄)
- `Observer`: 購読・解除・多重通知
- `PollingThread`: start/stop 冪等性、interval 変更の反映
- 各デバイスで inject → state 更新 → edge (Pressed/Released) が正しく立つ
- Gamepad: デッドゾーン適用、`leftStick` / `rightStick` の軸マッピング
- USB: 任意軸・任意ボタン ID の永続化、HID descriptor 受け渡し
- `InputSystem`: `initialize`/`shutdown` サイクル、`onDeviceConnection` 通知
- `InputConfig` に応じて生成するデバイスが切り替わること
- 遮断 (`tests/input/test_input_block.cpp`): 遮断中の各機器 (mouse / keyboard / gamepad / usb) の状態が中立で
  イベントが届かない (EG-IN-1)、入るときの「離した」が 1 回で振動が止まる (EG-IN-2)、出るときに押されたままの物が漏れない (EG-IN-3)、
  要求の独立と token の move / 破棄 (EG-IN-4)、要求が無いときは今までどおり (EG-IN-4、既存のテストも変えずに通る)、
  切り替えがフレーム境界だけ (`ThreadMode::Independent`)、遮断中の接続通知、token が `InputSystem` より長生き
- 無効版 (`tests/input/test_input_block_dummy.cpp`、`ERGO_BUILD_DUMMY=ON` のとき): `requestBlock` が空の token、`isBlocked` が偽 (EG-IN-5)
