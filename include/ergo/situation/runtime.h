#pragma once

/// Runtime - per tick: pick the active situation of every layer, blend the key values and
/// publish the Directive the host applies to picture and sound.
///
///     ergo::situation::Runtime runtime(loaded.set, loaded.lock);
///     ...
///     runtime.tick(facts, dt_ms);                     // once per tick
///     for (const auto& v : runtime.directive().values)
///         if (v.changed) host_apply(v.key, v.value, v.apply);
///
/// Thread-compatible: one thread (the game's tick thread), no locks inside.
/// tick() does not allocate once the strings it copies have reached their size (the directive
/// and all state are sized when the Runtime is built or its set is swapped).

#include "ergo/situation/condition.h"
#include "ergo/situation/definition.h"
#include "ergo/situation/facts.h"
#include "ergo/situation/lock.h"
#include "ergo/situation/value.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace ergo::situation {

struct DirectiveValue {
    std::string key;
    Value       value;
    Apply       apply   = Apply::Frame;
    bool        changed = false;     // differs from the previous tick's output (true on the first tick)
};

struct DirectiveNeed {
    std::string situation;
    std::string need_id;
    std::string asset;
    std::string kind;
    std::string file;
    std::string name;
    LockState   state = LockState::Missing;
};

struct Directive {
    std::vector<DirectiveValue> values;   // every key, in keys.json order
    std::vector<DirectiveNeed>  needs;    // needs of the active definitions, lowest layer first
};

enum class EventKind : uint8_t { Enter, Exit };

struct Event {
    EventKind   kind = EventKind::Enter;
    std::string layer;
    std::string id;
    uint64_t    tick = 0;
};

struct LayerSnapshot {
    std::string layer;
    std::string active;      // "" = empty layer
    std::string candidate;
    std::string pinned;
    int         enter_wait = 0;
    int         exit_wait  = 0;
};

struct DefinitionSnapshot {
    std::string              id;
    Tri                      when = Tri::Unknown;
    std::vector<std::string> missing;
};

struct Snapshot {
    uint64_t                        tick = 0;
    std::vector<LayerSnapshot>      layers;
    std::vector<DefinitionSnapshot> definitions;
};

class Runtime {
public:
    /// Events kept between two drain_events() calls; older ones are dropped beyond it.
    static constexpr std::size_t kMaxPendingEvents = 256;

    /// A set that is not usable() is ignored: the runtime then has no layer and no key.
    explicit Runtime(std::shared_ptr<const Set> set, std::shared_ptr<const AssetLock> lock = {});
    ~Runtime();

    Runtime(const Runtime&)            = delete;
    Runtime& operator=(const Runtime&) = delete;

    /// Selection, transitions and the directive. Once per tick.
    void tick(const Facts& facts, double dt_ms);
    /// With unit "page": the host calls this when a page advances. Counted by the next tick().
    void advance_unit();

    const Directive& directive() const;
    std::vector<Event> drain_events();
    /// The state after the last tick(). With `facts`, every definition is evaluated again to list
    /// the facts it misses; without, `when` is the value of the last tick and `missing` is empty.
    Snapshot snapshot(const Facts* facts = nullptr) const;

    /// Replace the set. A layer keeps its active definition when the new set still has that id on
    /// that layer, else it becomes empty; key outputs carry over by key name. An unusable set is refused.
    bool swap_set(std::shared_ptr<const Set> set, std::shared_ptr<const AssetLock> lock);
    /// Replace only the asset lock (the needs of the directive are resolved again).
    void set_lock(std::shared_ptr<const AssetLock> lock);

    const Set*       set() const;         // nullptr when the runtime holds no usable set
    const AssetLock* lock() const;
    uint64_t         tick_count() const;

    // Development. Without ERGO_SITUATION_DEV these change nothing and return false.
    bool pin(const std::string& layer, const std::string& id);
    void unpin(const std::string& layer);
    void unpin_all();
    bool preview(const std::string& key, const Value& value);
    void preview_clear();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

const char* to_string(EventKind kind);

} // namespace ergo::situation
