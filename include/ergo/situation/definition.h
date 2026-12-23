#pragma once

/// The situation set: layers, keys, facts, definitions and stage recipes (spec/feature/module/situation.md).

#include "ergo/situation/condition.h"
#include "ergo/situation/stage_recipe.h"
#include "ergo/situation/value.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace ergo::situation {

constexpr std::size_t kMaxLayers      = 16;
constexpr std::size_t kMaxKeys        = 512;
constexpr std::size_t kMaxDefinitions = 256;
constexpr std::size_t kMaxFactDefs    = 1024;
constexpr std::size_t kMaxNeeds       = 64;
constexpr std::size_t kMaxStages      = 1024;
constexpr int         kMaxHold        = 100000;
constexpr double      kMaxTransitionMs = 600000.0;

enum class Unit : uint8_t { Tick, Page };
enum class Blend : uint8_t { Linear, Step };
enum class Apply : uint8_t { Frame, Swap, Rebuild };

struct LayerDef {
    std::string id;
    std::string title;
};

struct KeyDef {
    std::string key;                 // [a-z0-9_.]{1,96}
    std::string channel;
    std::string title;
    ValueType   type    = ValueType::Number;
    bool        has_min = false;
    bool        has_max = false;
    double      min     = 0.0;
    double      max     = 0.0;
    Value       def;                 // default value
    Blend       blend   = Blend::Step;
    Apply       apply   = Apply::Frame;
};

struct FactDef {
    std::string fact;
    std::string title;
    std::string source;              // host / scene / cast / blackboard / marker (descriptive)
    std::string ref;
    ValueType   type = ValueType::Bool;
};

struct Need {
    std::string id;
    std::string asset;               // "asset:<...>"
    std::string kind;
};

struct KeyValue {
    std::string channel;
    std::string key;
    Value       value;
};

struct Definition {
    std::string id;
    std::string title;
    std::string layer;
    int         priority = 0;

    bool      has_when     = false;
    bool      when_invalid = false;  // `when` was present but could not be parsed (SIT-C03)
    Condition when;

    bool   has_enter_hold = false;
    int    enter_hold     = 0;
    bool   has_exit_hold  = false;
    int    exit_hold      = 0;
    bool   has_in_ms      = false;
    double in_ms          = 0.0;
    bool   has_out_ms     = false;
    double out_ms         = 0.0;

    std::vector<Need>     needs;
    std::vector<KeyValue> values;    // channels.<channel>.values flattened

    /// The JSON object this definition was read from ("" when built in code). to_json() starts
    /// from it, so `describe` and members this library does not know survive a round trip.
    std::string source_json;
};

struct Set {
    Unit                     unit       = Unit::Tick;
    std::vector<LayerDef>    layers;    // front = lowest layer
    int                      enter_hold = 0;
    int                      exit_hold  = 1;
    double                   in_ms      = 0.0;
    double                   out_ms     = 0.0;
    std::vector<KeyDef>      keys;
    std::vector<FactDef>     facts;
    std::vector<Definition>  definitions;
    std::vector<StageRecipe> stages;

    /// Set by the loaders and by seal_set() (check.h): true when no error finding remains.
    bool sealed_ok = false;

    /// Only a usable set may drive a Runtime.
    bool usable() const { return sealed_ok; }

    const Definition* find_definition(const std::string& id) const;
    const KeyDef*     find_key(const std::string& key) const;
    const FactDef*    find_fact(const std::string& fact) const;
    const StageRecipe* find_stage(const std::string& id) const;
    /// Index of the layer, or -1.
    int layer_index(const std::string& id) const;
};

/// `[a-z0-9_.]{1,96}`.
bool is_valid_key_name(std::string_view key);

const char* to_string(Unit unit);
const char* to_string(Blend blend);
const char* to_string(Apply apply);

} // namespace ergo::situation
