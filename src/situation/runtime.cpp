#include "ergo/situation/runtime.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

namespace ergo::situation {

namespace {

Value clamp_to_key(const KeyDef& key, Value value) {
    if (key.type == ValueType::Number && value.is_number()) {
        if (key.has_min && value.n < key.min) value.n = key.min;
        if (key.has_max && value.n > key.max) value.n = key.max;
    }
    return value;
}

struct DefInfo {
    int                                layer      = -1;
    int                                priority   = 0;
    int                                enter_hold = 0;
    int                                exit_hold  = 0;
    double                             in_ms      = 0.0;
    double                             out_ms     = 0.0;
    std::vector<std::pair<int, Value>> values;   // key index -> value (clamped)
    std::vector<DirectiveNeed>         needs;    // resolved against the lock
};

struct LayerState {
    std::vector<int> order;         // definitions of the layer: priority desc, id asc
    int              active      = -1;
    int              candidate   = -1;
    int              pinned      = -1;
    int              enter_count = 0;
    int              exit_count  = 0;
    bool             exiting     = false;
};

struct KeyState {
    Value  def;                      // default (clamped)
    Value  out;                      // blended output
    Value  target;
    double from        = 0.0;
    double elapsed     = 0.0;
    double total       = 0.0;
    bool   moving      = false;
    bool   has_preview = false;
    Value  preview;
    double switch_ms   = -1.0;       // duration of the layer switch that touched this key this tick
};

struct RawEvent {
    EventKind kind  = EventKind::Enter;
    int       layer = -1;
    int       def   = -1;
    uint64_t  tick  = 0;
};

} // namespace

struct Runtime::Impl {
    std::shared_ptr<const Set>       set;
    std::shared_ptr<const AssetLock> lock;

    std::vector<DefInfo>      defs;
    std::vector<LayerState>   layers;
    std::vector<KeyState>     keys;
    std::vector<const Value*> targets;   // scratch, one per key
    std::vector<Tri>          tri;       // last evaluation, one per definition
    Directive                 directive;
    std::vector<RawEvent>     raw_events;
    std::vector<Event>        held_events;   // events materialized before a set swap
    uint64_t                  tick          = 0;
    int                       pending_units = 0;
    bool                      first_tick    = true;
    bool                      needs_dirty   = true;

    void resolve_needs() {
        for (std::size_t i = 0; i < defs.size(); ++i) {
            const Definition& def = set->definitions[i];
            defs[i].needs.clear();
            for (const Need& need : def.needs) {
                DirectiveNeed out;
                out.situation = def.id;
                out.need_id   = need.id;
                out.asset     = need.asset;
                out.kind      = need.kind;
                if (const LockEntry* entry = lock ? lock->find(need.asset) : nullptr) {
                    out.state = entry->state;
                    out.file  = entry->file;
                    out.name  = entry->name;
                    if (out.kind.empty()) out.kind = entry->kind;
                }
                defs[i].needs.push_back(std::move(out));
            }
        }
        needs_dirty = true;
    }

    void build() {
        defs.clear();
        layers.clear();
        keys.clear();
        targets.clear();
        tri.clear();
        directive = Directive{};
        raw_events.clear();
        raw_events.reserve(Runtime::kMaxPendingEvents);
        first_tick  = true;
        needs_dirty = true;
        if (!set) return;

        layers.resize(set->layers.size());
        keys.resize(set->keys.size());
        targets.assign(set->keys.size(), nullptr);
        directive.values.resize(set->keys.size());
        for (std::size_t k = 0; k < keys.size(); ++k) {
            const KeyDef& key = set->keys[k];
            keys[k].def       = clamp_to_key(key, key.def);
            keys[k].out       = keys[k].def;
            keys[k].target    = keys[k].def;
            directive.values[k].key   = key.key;
            directive.values[k].apply = key.apply;
            directive.values[k].value = keys[k].def;
        }

        defs.resize(set->definitions.size());
        tri.assign(set->definitions.size(), Tri::Unknown);
        std::size_t total_needs = 0;
        for (std::size_t i = 0; i < defs.size(); ++i) {
            const Definition& def = set->definitions[i];
            DefInfo&          info = defs[i];
            info.layer      = set->layer_index(def.layer);
            info.priority   = def.priority;
            info.enter_hold = def.has_enter_hold ? def.enter_hold : set->enter_hold;
            info.exit_hold  = def.has_exit_hold ? def.exit_hold : set->exit_hold;
            info.in_ms      = def.has_in_ms ? def.in_ms : set->in_ms;
            info.out_ms     = def.has_out_ms ? def.out_ms : set->out_ms;
            for (const KeyValue& kv : def.values) {
                for (std::size_t k = 0; k < set->keys.size(); ++k) {
                    if (set->keys[k].key != kv.key) continue;
                    info.values.emplace_back(static_cast<int>(k), clamp_to_key(set->keys[k], kv.value));
                    break;
                }
            }
            if (info.layer >= 0) layers[static_cast<std::size_t>(info.layer)].order.push_back(static_cast<int>(i));
            total_needs += def.needs.size();
        }
        for (LayerState& layer : layers) {
            std::sort(layer.order.begin(), layer.order.end(), [this](int a, int b) {
                const DefInfo& da = defs[static_cast<std::size_t>(a)];
                const DefInfo& db = defs[static_cast<std::size_t>(b)];
                if (da.priority != db.priority) return da.priority > db.priority;
                return set->definitions[static_cast<std::size_t>(a)].id < set->definitions[static_cast<std::size_t>(b)].id;
            });
        }
        directive.needs.reserve(total_needs);
        resolve_needs();
    }

    void push_event(EventKind kind, int layer, int def) {
        if (raw_events.size() >= Runtime::kMaxPendingEvents) raw_events.erase(raw_events.begin());
        RawEvent e;
        e.kind  = kind;
        e.layer = layer;
        e.def   = def;
        e.tick  = tick;
        raw_events.push_back(e);
    }

    void mark_keys(int def, double duration) {
        if (def < 0) return;
        for (const auto& value : defs[static_cast<std::size_t>(def)].values) {
            keys[static_cast<std::size_t>(value.first)].switch_ms = duration;
        }
    }

    void switch_to(int layer_index, int next, double duration) {
        LayerState& layer = layers[static_cast<std::size_t>(layer_index)];
        const int   old   = layer.active;
        if (old >= 0) push_event(EventKind::Exit, layer_index, old);
        if (next >= 0) push_event(EventKind::Enter, layer_index, next);
        mark_keys(old, duration);
        mark_keys(next, duration);
        layer.active      = next;
        layer.candidate   = -1;
        layer.enter_count = 0;
        layer.exit_count  = 0;
        layer.exiting     = false;
        needs_dirty       = true;
    }

    void select(int layer_index, int units) {
        LayerState& layer = layers[static_cast<std::size_t>(layer_index)];
        if (layer.pinned >= 0) {
            if (layer.active != layer.pinned) {
                switch_to(layer_index, layer.pinned, defs[static_cast<std::size_t>(layer.pinned)].in_ms);
            }
            layer.candidate   = -1;
            layer.enter_count = 0;
            layer.exit_count  = 0;
            layer.exiting     = false;
            return;
        }
        int best = -1;
        for (const int i : layer.order) {
            if (tri[static_cast<std::size_t>(i)] == Tri::True) {
                best = i;
                break;
            }
        }
        const bool active_true = layer.active >= 0 && tri[static_cast<std::size_t>(layer.active)] == Tri::True;
        int        challenger  = best;
        if (layer.active >= 0) {
            if (active_true) {
                layer.exiting    = false;
                layer.exit_count = 0;
                // While the active one still holds, only a strictly higher priority may take over.
                const bool higher = best >= 0 && best != layer.active &&
                                    defs[static_cast<std::size_t>(best)].priority >
                                        defs[static_cast<std::size_t>(layer.active)].priority;
                if (!higher) challenger = -1;
            } else if (!layer.exiting) {
                layer.exiting    = true;
                layer.exit_count = 0;
            } else {
                layer.exit_count += units;
            }
        }
        if (challenger != layer.candidate) {
            layer.candidate   = challenger;
            layer.enter_count = 0;
        } else if (challenger >= 0) {
            layer.enter_count += units;
        }
        if (challenger >= 0 && layer.enter_count >= defs[static_cast<std::size_t>(challenger)].enter_hold) {
            switch_to(layer_index, challenger, defs[static_cast<std::size_t>(challenger)].in_ms);
            return;
        }
        if (layer.active >= 0 && !active_true && challenger < 0 &&
            layer.exit_count >= defs[static_cast<std::size_t>(layer.active)].exit_hold) {
            switch_to(layer_index, -1, defs[static_cast<std::size_t>(layer.active)].out_ms);
        }
    }

    void advance_transitions(double dt_ms) {
        for (KeyState& key : keys) {
            if (!key.moving) continue;
            key.elapsed += dt_ms;
            if (key.elapsed >= key.total) {
                key.out.n  = key.target.n;
                key.moving = false;
            } else {
                key.out.n = key.from + (key.target.n - key.from) * (key.elapsed / key.total);
            }
        }
    }

    void retarget() {
        for (std::size_t k = 0; k < keys.size(); ++k) targets[k] = &keys[k].def;
        for (const LayerState& layer : layers) {
            if (layer.active < 0) continue;
            for (const auto& value : defs[static_cast<std::size_t>(layer.active)].values) {
                targets[static_cast<std::size_t>(value.first)] = &value.second;
            }
        }
        for (std::size_t k = 0; k < keys.size(); ++k) {
            KeyState& key = keys[k];
            if (*targets[k] == key.target) continue;
            key.target = *targets[k];
            const bool linear = set->keys[k].blend == Blend::Linear && key.target.is_number() && key.out.is_number();
            if (linear && key.switch_ms > 0.0 && !first_tick) {
                key.from    = key.out.n;
                key.elapsed = 0.0;
                key.total   = key.switch_ms;
                key.moving  = true;
            } else {
                key.out    = key.target;
                key.moving = false;
            }
        }
    }

    void publish() {
        for (std::size_t k = 0; k < keys.size(); ++k) {
            const KeyState& key   = keys[k];
            const Value&    value = key.has_preview ? key.preview : key.out;
            DirectiveValue& out   = directive.values[k];
            out.changed = first_tick || value != out.value;
            if (out.changed) out.value = value;
        }
        if (!needs_dirty) return;
        directive.needs.clear();
        for (const LayerState& layer : layers) {
            if (layer.active < 0) continue;
            for (const DirectiveNeed& need : defs[static_cast<std::size_t>(layer.active)].needs) {
                directive.needs.push_back(need);
            }
        }
        needs_dirty = false;
    }

    Event materialize(const RawEvent& raw) const {
        Event e;
        e.kind  = raw.kind;
        e.tick  = raw.tick;
        e.layer = set->layers[static_cast<std::size_t>(raw.layer)].id;
        e.id    = set->definitions[static_cast<std::size_t>(raw.def)].id;
        return e;
    }

    int find_definition(int layer, const std::string& id) const {
        for (std::size_t i = 0; i < defs.size(); ++i) {
            if (defs[i].layer == layer && set->definitions[i].id == id) return static_cast<int>(i);
        }
        return -1;
    }

    const std::string& id_of(int def) const {
        static const std::string kNone;
        return def < 0 ? kNone : set->definitions[static_cast<std::size_t>(def)].id;
    }
};

Runtime::Runtime(std::shared_ptr<const Set> set, std::shared_ptr<const AssetLock> lock)
    : impl_(std::make_unique<Impl>()) {
    if (set && set->usable()) {
        impl_->set  = std::move(set);
        impl_->lock = std::move(lock);
    }
    impl_->build();
}

Runtime::~Runtime() = default;

void Runtime::tick(const Facts& facts, double dt_ms) {
    Impl& s = *impl_;
    if (!s.set) return;
    const double dt = (std::isfinite(dt_ms) && dt_ms > 0.0) ? dt_ms : 0.0;
    const int units = s.set->unit == Unit::Tick ? 1 : s.pending_units;
    s.pending_units = 0;

    s.advance_transitions(dt);
    for (std::size_t i = 0; i < s.defs.size(); ++i) {
        const Definition& def = s.set->definitions[i];
        // No `when`: never active through facts (only when pinned or staged).
        s.tri[i] = def.has_when ? evaluate(def.when, facts) : Tri::False;
    }
    for (KeyState& key : s.keys) key.switch_ms = -1.0;
    for (std::size_t l = 0; l < s.layers.size(); ++l) s.select(static_cast<int>(l), units);
    s.retarget();
    s.publish();
    s.first_tick = false;
    ++s.tick;
}

void Runtime::advance_unit() {
    if (impl_->pending_units < kMaxHold) ++impl_->pending_units;
}

const Directive& Runtime::directive() const { return impl_->directive; }

std::vector<Event> Runtime::drain_events() {
    Impl&              s = *impl_;
    std::vector<Event> out = std::move(s.held_events);
    s.held_events.clear();
    for (const RawEvent& raw : s.raw_events) out.push_back(s.materialize(raw));
    s.raw_events.clear();
    return out;
}

Snapshot Runtime::snapshot(const Facts* facts) const {
    const Impl& s = *impl_;
    Snapshot    out;
    out.tick = s.tick;
    if (!s.set) return out;
    for (std::size_t l = 0; l < s.layers.size(); ++l) {
        const LayerState& layer = s.layers[l];
        LayerSnapshot     item;
        item.layer      = s.set->layers[l].id;
        item.active     = s.id_of(layer.active);
        item.candidate  = s.id_of(layer.candidate);
        item.pinned     = s.id_of(layer.pinned);
        item.enter_wait = layer.enter_count;
        item.exit_wait  = layer.exit_count;
        out.layers.push_back(std::move(item));
    }
    for (std::size_t i = 0; i < s.defs.size(); ++i) {
        const Definition&  def = s.set->definitions[i];
        DefinitionSnapshot item;
        item.id   = def.id;
        item.when = s.tri[i];
        if (facts && def.has_when) item.when = evaluate(def.when, *facts, &item.missing);
        out.definitions.push_back(std::move(item));
    }
    return out;
}

bool Runtime::swap_set(std::shared_ptr<const Set> set, std::shared_ptr<const AssetLock> lock) {
    if (!set || !set->usable()) return false;
    Impl& s = *impl_;

    // Carry over by name: events already raised, the active / pinned id of each layer, key state.
    std::vector<Event> events = drain_events();
    std::map<std::string, std::pair<std::string, std::string>> layer_ids;   // layer -> (active, pinned)
    std::map<std::string, KeyState>                            key_state;
    if (s.set) {
        for (std::size_t l = 0; l < s.layers.size(); ++l) {
            layer_ids[s.set->layers[l].id] = {s.id_of(s.layers[l].active), s.id_of(s.layers[l].pinned)};
        }
        for (std::size_t k = 0; k < s.keys.size(); ++k) key_state[s.set->keys[k].key] = s.keys[k];
    }
    const bool was_first = s.first_tick;

    s.set  = std::move(set);
    s.lock = std::move(lock);
    s.build();
    s.held_events = std::move(events);
    s.first_tick  = was_first;

    for (std::size_t l = 0; l < s.layers.size(); ++l) {
        const auto found = layer_ids.find(s.set->layers[l].id);
        if (found == layer_ids.end()) continue;
        s.layers[l].active = s.find_definition(static_cast<int>(l), found->second.first);
        s.layers[l].pinned = s.find_definition(static_cast<int>(l), found->second.second);
    }
    for (std::size_t k = 0; k < s.keys.size(); ++k) {
        const KeyDef& key   = s.set->keys[k];
        const auto    found = key_state.find(key.key);
        if (found == key_state.end() || found->second.out.type != key.type) continue;
        KeyState& state = s.keys[k];
        state.out       = clamp_to_key(key, found->second.out);
        // A transition under way keeps going; a target the new set changes is picked up on the next tick.
        state.target = found->second.target.type == key.type ? clamp_to_key(key, found->second.target) : state.out;
        state.from    = found->second.from;
        state.elapsed = found->second.elapsed;
        state.total   = found->second.total;
        state.moving  = found->second.moving && state.target.is_number();
        if (found->second.has_preview && found->second.preview.type == key.type) {
            state.has_preview = true;
            state.preview     = clamp_to_key(key, found->second.preview);
        }
        s.directive.values[k].value = state.has_preview ? state.preview : state.out;
    }
    return true;
}

void Runtime::set_lock(std::shared_ptr<const AssetLock> lock) {
    impl_->lock = std::move(lock);
    if (impl_->set) impl_->resolve_needs();
}

const Set* Runtime::set() const { return impl_->set.get(); }

const AssetLock* Runtime::lock() const { return impl_->lock.get(); }

uint64_t Runtime::tick_count() const { return impl_->tick; }

bool Runtime::pin(const std::string& layer, const std::string& id) {
    Impl& s = *impl_;
    if (!dev_build() || !s.set) return false;
    const int l = s.set->layer_index(layer);
    if (l < 0) return false;
    const int def = s.find_definition(l, id);
    if (def < 0) return false;
    s.layers[static_cast<std::size_t>(l)].pinned = def;
    return true;
}

void Runtime::unpin(const std::string& layer) {
    Impl& s = *impl_;
    if (!s.set) return;
    const int l = s.set->layer_index(layer);
    if (l >= 0) s.layers[static_cast<std::size_t>(l)].pinned = -1;
}

void Runtime::unpin_all() {
    for (LayerState& layer : impl_->layers) layer.pinned = -1;
}

bool Runtime::preview(const std::string& key, const Value& value) {
    Impl& s = *impl_;
    if (!dev_build() || !s.set) return false;
    for (std::size_t k = 0; k < s.keys.size(); ++k) {
        const KeyDef& def = s.set->keys[k];
        if (def.key != key) continue;
        if (def.type != value.type) return false;
        s.keys[k].has_preview = true;
        s.keys[k].preview     = clamp_to_key(def, value);
        return true;
    }
    return false;
}

void Runtime::preview_clear() {
    for (KeyState& key : impl_->keys) key.has_preview = false;
}

const char* to_string(EventKind kind) { return kind == EventKind::Enter ? "enter" : "exit"; }

} // namespace ergo::situation
