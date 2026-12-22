# WorldTime モジュール定義

## 概要

ゲーム全体の **time scale** (ワールド時間倍率) を一元管理するモジュール。
代表的な用途:

- **ヒットストップ**: 被弾・打撃時に短時間ゲーム時間を完全停止し打撃感を演出
- **ヒットスロー**: フェードイン → 一定値ホールド → フェードアウトの 3 段階
  でゆるやかな時間減速演出
- **停止の要求**: ライブレビューやデバッガなど複数の要求元が「ワールド時間を
  止めてほしい」と要求する。1 件でも生きていれば止まる

Ergo のホストはこのモジュールを **ワールド時間の基本実装** として使う
(シミュレーションと演出は world、UI・計測・ライブレビューは real)。

参考実装: VGA-Team2026/Foundation の `WorldTimeScale` 機能 (Unity)。
Ergo 版は Unity 依存を取り払った C++17 ポート。

## カテゴリ
システム (ゲームプレイ)

## 所属ドメイン
ゲームプレイ / 演出

## 必要なデータ

- 実時間 `real_dt` (秒)。ホストが毎フレーム供給
- HitStop パラメータ: `duration`
- HitSlow パラメータ: `duration / center_weight / center_time_scale /
  center_hold_time / ease`
- 通知先 `ITimeScaleTarget` の登録テーブル
- 停止の要求: token (`PauseToken`、0 は無効) と診断用の理由 (64 バイトまで)

## 依存

- C++17 標準ライブラリ
- (テスト) GoogleTest 互換 mini-gtest

## 変数

- 現在のフェーズ `Phase` (None / HitStopActive / HitSlowIn / HitSlowLoop / HitSlowOut)
- 効果倍率 `effect_time_scale` (HitStop / HitSlow だけの結果)
- 実効倍率 `current_time_scale` = 停止中 ? 0 : 効果倍率
- 停止の要求の一覧 (token ごとに独立)
- ワールド時刻 `world_time_seconds` (`world_dt` の累積、`double`)
- HitStop 残り時間
- HitSlow 全体パラメータ + 経過時間 (`duration / hold_time / ease / elapsed`)
- 登録された `ITimeScaleTarget` の vector

## 設計上の決定

- **単一アクティブ効果** (上書きモデル)。新規 `hit_stop` / `hit_slow` は
  既存の効果を打ち切って置き換える。多重要求のマージはしない (Foundation
  と同じ挙動)。
- **Push-pull 両対応**: `update(real_dt)` の戻り値で current_scale を
  受け取りつつ、登録済み `ITimeScaleTarget::on_time_scale_update(scale)`
  にも毎フレーム通知する
- **easing は内蔵の最小実装** (Linear / InQuad / OutQuad / InOutQuad /
  InCubic / OutCubic / InOutCubic)。DOTween 等の外部依存は持たない
- **Quantize はスコープ外**。Foundation 側は `Quantizer` 連携を持つが
  Ergo にはまだ Quantizer モジュールが無い (`ergo_sound` 内のクォンタイザ
  は別目的)。必要になったら別途連携を足す
- リリースビルドでも常時有効 (gameplay 機能のため compile-strippable に
  しない)
- **停止は効果の上に重ねる**: `実効倍率 = 停止中 ? 0 : 効果倍率`。停止中は効果を
  凍結し (HitStop の残り時間・HitSlow の経過時間を進めない)、再開したフレームから
  続きを進める。効果の意味 (単一効果・上書き、HitSlow の経過は実時間) は変えない
- **停止の要求は要求元ごとに独立**。カウンタではなく token で持つので、二重解放や
  他人の token で別の要求が外れることがない
- 持続するスロー再生 (基準倍率) は持たない。足すときも停止の API と両立させる
- **音は止めない**。BGM などを止めたいホストは `ITimeScaleTarget` で実効倍率を受け、
  0 のときにどうするかを自分で決める
- 停止の要求は `ergo_render::FrameContext` に項目を足さない。`FrameContext::dt` は
  ワールド時間の経過と定義し、実時間が要るものは自分の `tick(real_dt)` で受け取る
- Vulkan・GLFW・Tela・curl などに依存しない (Emscripten でもビルドできる状態を保つ)

### 不変条件

- **EG-WT-1**: 停止中の `advance()` は `world_dt = 0` を返し、HitStop の残り時間と
  HitSlow の経過時間を進めない。再開したフレームから続きを進める
- **EG-WT-2**: 停止の要求は要求元ごとに独立。ある要求の解放が他の要求を解放しない。
  `force_stop()` は効果だけを打ち切り、停止の要求には触れない
- **EG-WT-3**: 何も要求していなければ、戻り値・フェーズ・observer への通知は停止の
  導入前と同じ
- **EG-WT-4**: observer への通知は、毎フレームのものも `force_stop()` がその場で出す
  ものも実効倍率で行う (停止中は 0)。停止中に `force_stop()` を呼んでも 1.0 は通知しない
- **EG-WT-5**: `world_time_seconds()` は減らない。停止中は増えない

## 作業

### 入力 (Engine API)

- `Engine::instance()` — singleton accessor
- `hit_stop(duration_seconds)` — 即時停止を発動。既存効果を上書き
- `hit_slow(duration, center_weight, center_time_scale, center_hold_time,
  ease = InOutQuad)` — 3 段階スロー。既存効果を上書き
- `force_stop()` — 効果を即座に解除して効果倍率を 1.0 に戻す (停止の要求は残す)
- `acquire_pause(reason)` — 停止の要求を 1 件足し、token (0 以外) を返す
- `release_pause(token)` — 要求を 1 件外す。冪等 (0・未知・解放済みは何もしない)
- `register_target(ITimeScaleTarget*)` — observer 登録
- `unregister_target(ITimeScaleTarget*)` — observer 解除
- `advance(real_dt)` — 1 フレーム進めて `FrameTimes` を返す + observer 通知
- `update(real_dt)` — `advance(real_dt).world_dt` を返す薄い包み (既存ホスト向け)

### 出力

- `advance()` 戻り値 `FrameTimes { real_dt, world_dt, time_scale, paused }`
  (`world_dt = real_dt * 実効倍率`、`real_dt` は負を 0 に丸めた値)
- `update()` 戻り値: `real_dt * current_time_scale`
- `current_time_scale()` (実効倍率)、`effect_time_scale()` (効果倍率)、
  `is_paused()`、`pause_count()`、`world_time_seconds()`、`current_phase()`、
  `is_hit_stop()`、`is_hit_slow()`、`target_count()` の状態クエリ
- 各 `ITimeScaleTarget::on_time_scale_update(time_scale)` を毎フレーム実効倍率で呼び出し

### タスク

- HitStop: `time_scale = 0`、残り時間を実時間で減らし、**残り時間が 0 を切った**
  フレームでリリース (= time_scale を 1 に戻し、そのフレームの戻り値は `real_dt`、
  observer 通知も 1.0)。Foundation 実装は「残り時間が 0 になった次のフレーム」で
  release だが、Ergo 版はゲームループが 1 フレーム余分に止まらない方が直感的と
  判断し前倒し
- HitSlow: `elapsed_time` を実時間で進め、3 フェーズ (In / Loop / Out) を計算
  - In:   `elapsed < transition` → `lerp(1.0, center, ease(elapsed / transition))`
  - Loop: `elapsed < transition + hold` → `center`
  - Out:  それ以後 → `lerp(center, 1.0, ease((elapsed - transition - hold) / transition))`
  - `transition = (duration - hold) / 2`
- 期限切れで Phase = None に戻し `time_scale = 1.0` を notify
- Observer 通知時に nullptr 化されたターゲットは自動除去 (Foundation 互換)
- `register_target` の重複登録は無視
- `force_stop` は効果の状態を初期化し、実効倍率 (1.0、停止中は 0) を 1 度 notify
- 停止中の `advance`: 効果を進めず `world_dt = 0`、`time_scale = 0` を notify、
  `world_time_seconds` は据え置き。フェーズはそのまま (HitStop 中に止めれば
  `HitStopActive` のまま)
- 停止の要求の token は 1 から順に振り、0 と保持中の値を飛ばす。理由は 64 バイトで
  切る (UTF-8 の途中では切らない)

### 無効版 (`ergo_world_time_dummy`)

リンク時に機能を外す `src/world_time/world_time_dummy.cpp` も同じ関数を持つ:
効果は無視、`acquire_pause` は 0 を返し、`is_paused` は偽、`advance` は
`world_dt = real_dt` (`time_scale = 1`、`paused = false`)、`world_time_seconds` は
`world_dt` の累積。ライブレビューは 0 の token を「このアプリは停止できない」と表示する。

### プラットフォーム別タスク

- 全 OS 同等。プラットフォーム依存なし。

## 利用例

```cpp
class Camera : public ergo::world_time::ITimeScaleTarget {
public:
    void on_time_scale_update(float scale) override {
        // スケールに応じてカメラ揺れを抑制するなど
        shake_intensity_ = base_intensity_ * scale;
    }
};

// 初期化:
Camera cam;
ergo::world_time::Engine::instance().register_target(&cam);

// 被弾時:
ergo::world_time::Engine::instance().hit_stop(0.06f);   // 60ms 完全停止

// 必殺技開始:
ergo::world_time::Engine::instance().hit_slow(
    /*duration*/ 0.8f,
    /*center_weight*/ 0.0f,        // 互換引数 (現状未使用、Foundation 互換)
    /*center_time_scale*/ 0.2f,    // ホールド中の倍率
    /*center_hold_time*/ 0.2f,     // 中央のホールド時間
    ergo::world_time::Ease::InOutQuad);

// メインループ (1 フレームに 1 回だけ advance する):
float real_dt = host_clock_dt();   // ホストの実時間 dt (例: ergo::frame::dt_seconds())
auto  times   = ergo::world_time::Engine::instance().advance(real_dt);
world.update(times.world_dt);      // シミュレーション・演出・ctx.anim は world
ui.update(times.real_dt);          // UI・計測・ライブレビューは real

// ライブレビューの赤入れ中など (要求元ごとに token を持つ):
auto& wt = ergo::world_time::Engine::instance();
ergo::world_time::PauseToken token = wt.acquire_pause("live_review");
// ... 停止中も UI は real_dt で動く ...
wt.release_pause(token);           // 他の要求が残っていれば止まったまま
```

他モジュール (input / actor / character / health / bind / audio) と組み合わせた
フレーム内の呼び出し順と、real / world のどちらの dt を渡すかは
[`spec/setup/integrate-modules.md`](../../setup/integrate-modules.md) にまとめてあり、
`examples/compose_loop/main.cpp` が動く参照実装 (ctest の `example_compose_loop`)。

# テスト

- 何も発動していなければ `update(dt)` は `dt` を返し phase は None / scale は 1.0
- `hit_stop(0.1)` 直後に `update(0.05)` → scale 0、戻り値 0、phase HitStopActive
- HitStop 残り時間が 0 を超えて経過すると phase が None に戻り scale が 1.0
- 新しい `hit_stop` は前の効果を即上書きする (時間が延長されるのではなく置換)
- `hit_slow` の各フェーズ境界 (In/Loop/Out) で正しい scale が出る
- HitSlow 中に `force_stop` で即 None / scale 1.0 に戻る
- 登録済み observer は毎 update で `on_time_scale_update` を受ける
- 同じ observer を 2 度 register しても 1 つしか登録されない
- nullptr 化された target は次の update で除去される
- `Linear` ease で In フェーズの scale が線形補間される (代表的サンプル点で検証)
- 何も要求していなければ `advance` は `update` と同じ値を返し `paused = false`
- 停止中の `advance` は `world_dt = 0` / `time_scale = 0` / `paused = true`
- 停止中は HitStop の残り時間・HitSlow の経過時間が進まず、再開後に続きから進む
- 停止の要求は独立 (片方の解放・二重解放・0 や未知の token で他方が外れない)
- 停止中の `force_stop` は効果だけを打ち切り、observer に 0 を通知する (1.0 は出ない)
- observer は停止中に 0、再開後に効果倍率を受け取る
- `world_time_seconds` は `world_dt` の累積で、停止中・負の dt では増えも減りもしない
- 無効版: `acquire_pause` は 0、`advance` は `world_dt = real_dt`
  (`tests/world_time/test_world_time_dummy.cpp`、`ERGO_BUILD_DUMMY=ON` のとき)
