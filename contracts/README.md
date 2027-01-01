# Ergo の契約の書き方

書式の正本は AIFormat の `FORMAT_CONTRACT.md`、何を契約にするかの規約は `cpp/RULE_CODE_CPP.md` §C5.9 である。
ここには Ergo だけの決まりを書く。メモリの運用は [`memory.architecture.json`](../memory.architecture.json) が正本で、
契約はその宣言に合わせる。

## ファイル

- `contracts/<対象>_cnt.hpp` に置き、名前空間は `ergo::<モジュール>::contract` とする。先頭に `// Domain: <spec/domains の名前>` を書く。
- `contracts/README.md` は `foundation`、個々の契約は対象のドメインの `membership` に足す。
- 製品のソース、公開ヘッダ (`include/ergo/`) から include しない。使うのは試験と Augur だけ。
- 契約の試験は C++20 で組む。Ergo の既定は C++17 なので、試験のターゲットだけ上書きする (`ergo_math` と同じやり方)。
- **試験のビルドで Lorica を参照する設定は、まだ無い。** 最初の契約を足す PR で、試験だけに閉じて入れる。

## 最初に書く契約

宣言した領域のうち、間違えたときの被害が大きい入口から書く。まだ 1 件もない。

| 領域 | 関数 | 約束すること |
|---|---|---|
| `physics-bodies` | `World::create_body` | 満杯なら `INVALID_BODY`。それ以外は、返した番号の剛体がある |
| `physics-bodies` | `World::destroy_body` | 消した番号の剛体は無い。使い回した後も無いことは、番号に世代を足してから書く |
| `bound-variables` | `Engine::unbind` | 解除した番号からは、読み書きしない |
| `voices` | `AudioEngine::stop` | 止めた番号は、以後ずっと「鳴っていない」 |

## 例

2026-12-31 に、本物の関数へ重ねて動かした例 (clang 18 と GCC、C++20)。

```cpp
// Domain: physics
#pragma once
#include "ergo/physics2d/world.h"
#include <lorica/contract_overlay.hpp>

#include <utility>

namespace ergo::physics2d::contract {

// values: def=derived, shape=derived
inline constexpr auto world_create_body = [](auto on) {
    return std::move(on)
        .post([](BodyHandle r, const World& self, const BodyDef&, const Shape&) { return r == INVALID_BODY || self.get_body(r) != nullptr; },
              "満杯なら INVALID_BODY。それ以外は、返した番号の剛体がある");
};

// values: handle=derived (消えた番号も来る)
inline constexpr auto world_destroy_body = [](auto on) {
    return std::move(on)
        .post([](const World& self, BodyHandle handle) { return self.get_body(handle) == nullptr; }, "消した後、その番号の剛体は無い");
};

} // namespace ergo::physics2d::contract
```

試験では、本物の関数に重ねる。同じ名前の関数とぶつかるので、`using namespace ergo::<モジュール>::contract` は書かない。

```cpp
const auto destroy = ergo::physics2d::contract::world_destroy_body(LORICA_CONTRACT(&ergo::physics2d::World::destroy_body));
ergo::physics2d::World world;
const auto body = world.create_body({}, {});
EXPECT_TRUE(destroy.test(world, body));
EXPECT_TRUE(destroy.test(world, body));   // 2 度目も「居ない」のまま
```

## 今ある契約

`augur.contracts.json` に登録しているのは JavaScript (`.mjs`) の契約だけで、今の形を続ける。
C++ の契約は、Augur が新しい形を読めるようになるまで登録せず、gtest の `test()` で使う。
`contract-runtime.mjs` は Augur が生成するので、手で直さない。
