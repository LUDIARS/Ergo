#include "ergo/situation/analysis_config.h"

#include "ergo/situation/stage_recipe.h"
#include "ergo/situation/trace.h"
#include "set_parse.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

constexpr std::size_t kMaxConfigBytes = 1024 * 1024;
constexpr std::size_t kMaxLayerFacts  = 16;

bool contains(const std::vector<std::string>& list, const std::string& item) {
    return std::find(list.begin(), list.end(), item) != list.end();
}

/// Reads members and remembers whether everything was usable.
class ConfigReader {
public:
    explicit ConfigReader(std::vector<Finding>& findings) : findings_(findings) {}

    void fail(const std::string& member, std::string message) {
        findings_.push_back(detail::make_finding(Severity::Error, "CFG-C01", "", member, std::move(message)));
        ok_ = false;
    }
    bool ok() const { return ok_; }

    void path(const jsonm::JsonValue& root, const char* key, bool required, std::string& out) {
        const jsonm::JsonValue* v = root.find(key);
        if (!v) {
            if (required) fail(key, "is missing");
            return;
        }
        out = v->as_string();
        if (!is_contained_relative_path(out)) fail(key, "'" + out + "' is not a path inside the root");
    }

    void number(const jsonm::JsonValue& root, const char* key, double lo, double hi, double& out) {
        bool bad = false;
        detail::number_member(root, key, lo, hi, out, bad);
        if (bad) fail(key, "is out of range");
    }

    bool length(const jsonm::JsonValue& root, const std::string& member, std::uint64_t& out) {
        double n = 0.0;
        bool   bad = false;
        const bool has = detail::number_member(root, "min_length", 0.0, static_cast<double>(kMaxTraceTime), n, bad);
        if (bad || std::floor(n) != n) {
            fail(member, "must be a whole number from 0");
            return false;
        }
        out = static_cast<std::uint64_t>(n);
        return has;
    }

    void names(const jsonm::JsonValue& root, const char* key, const std::string& member,
               std::vector<std::string>& out) {
        const jsonm::JsonValue* v = root.find(key);
        if (!v) return;
        out.clear();
        if (!v->is_array() || !v->a) return fail(member, "must be a list of names");
        for (const jsonm::JsonValue& item : *v->a) {
            if (!item.is_string() || item.s.empty()) return fail(member, "must be a list of names");
            if (!contains(out, item.s)) out.push_back(item.s);
        }
    }

private:
    std::vector<Finding>& findings_;
    bool                  ok_ = true;
};

void read_idle(ConfigReader& read, const jsonm::JsonValue& root, const std::string& member, LayerRule& out) {
    const jsonm::JsonValue* idle = root.find("idle");
    if (!idle) return;
    if (!idle->is_object() || !idle->o) return read.fail(member, "must map a fact to a list of values");
    for (const auto& [fact, list] : *idle->o) {
        if (!contains(out.facts, fact) || !list.is_array() || !list.a) {
            read.fail(member, "'" + fact + "' must be a fact of this layer with a list of values");
            continue;
        }
        std::vector<Value>& values = out.idle[fact];
        for (const jsonm::JsonValue& item : *list.a) {
            Value value;
            if (detail::value_from_json(item, value)) values.push_back(std::move(value));
            else read.fail(member, "'" + fact + "' lists something that is not a bool, number or string");
        }
    }
}

void check_layer_facts(ConfigReader& read, const std::string& member, const LayerRule& layer) {
    if (layer.facts.empty() || layer.facts.size() > kMaxLayerFacts) {
        read.fail(member + ".facts", "needs 1.." + std::to_string(kMaxLayerFacts) + " facts");
    }
    for (const std::string& fact : layer.facts) {
        if (fact.rfind("obs.ui", 0) == 0) {
            read.fail(member + ".facts", "'" + fact + "': a window or a menu must not end a situation");
        } else if (is_reserved_fact_name(fact) && !contains(known_observed_facts(), fact)) {
            read.fail(member + ".facts", "'" + fact + "' is not something the cards give");
        }
    }
    for (const std::string& fact : layer.condition_facts) {
        if (is_reserved_fact_name(fact)) {
            read.fail(member + ".condition_facts", "'" + fact + "' does not exist while the game runs");
        }
    }
}

LayerRule read_layer(ConfigReader& read, const jsonm::JsonValue& root, const std::string& member) {
    LayerRule layer;
    layer.layer = detail::string_member(root, "layer");
    if (!is_valid_id(layer.layer)) read.fail(member + ".layer", "'" + layer.layer + "' is not a layer id");
    read.names(root, "facts", member + ".facts", layer.facts);
    read.names(root, "condition_facts", member + ".condition_facts", layer.condition_facts);
    read_idle(read, root, member + ".idle", layer);
    layer.has_min_length = read.length(root, member + ".min_length", layer.min_length);
    if (contains(layer.facts, "obs.place")) layer.assets = draftable_asset_kinds();
    read.names(root, "assets", member + ".assets", layer.assets);
    for (const std::string& kind : layer.assets) {
        if (!contains(draftable_asset_kinds(), kind)) read.fail(member + ".assets", "'" + kind + "' cannot be drafted");
    }
    check_layer_facts(read, member, layer);
    return layer;
}

void read_layers(ConfigReader& read, const jsonm::JsonValue& root, AnalysisConfig& out) {
    const jsonm::JsonValue* layers = root.find("layers");
    if (!layers || !layers->is_array() || !layers->a || layers->a->empty() || layers->a->size() > kMaxLayers) {
        return read.fail("layers", "must list 1.." + std::to_string(kMaxLayers) + " layers");
    }
    std::set<std::string> seen;
    for (std::size_t i = 0; i < layers->a->size(); ++i) {
        const std::string member = "layers[" + std::to_string(i) + "]";
        LayerRule         layer  = read_layer(read, (*layers->a)[i], member);
        if (!seen.insert(layer.layer).second) read.fail(member + ".layer", "is listed twice");
        out.layers.push_back(std::move(layer));
    }
}

void read_bind(ConfigReader& read, const jsonm::JsonValue& root, AnalysisConfig& out) {
    const jsonm::JsonValue* bind = root.find("bind");
    if (!bind) return;
    if (!bind->is_object() || !bind->o) return read.fail("bind", "must map an asset kind to {channel, key}");
    for (const auto& [kind, item] : *bind->o) {
        AssetBind entry{detail::string_member(item, "channel"), detail::string_member(item, "key")};
        if (!contains(draftable_asset_kinds(), kind) || entry.channel.empty() || entry.key.empty()) {
            read.fail("bind." + kind, "needs a known kind with channel and key");
            continue;
        }
        out.bind[kind] = std::move(entry);
    }
}

} // namespace

const std::vector<std::string>& known_observed_facts() {
    static const std::vector<std::string> kFacts = {"obs.place",  "obs.time",        "obs.weather",    "obs.activity",
                                                    "obs.indoor", "obs.light.level", "obs.light.tone", "obs.tension"};
    return kFacts;
}

const std::vector<std::string>& draftable_asset_kinds() {
    static const std::vector<std::string> kKinds = {"sound.ambience", "sound.sfx", "sound.music", "look.preset"};
    return kKinds;
}

bool parse_analysis_config(std::string_view json, AnalysisConfig& out, std::vector<Finding>& findings) {
    out      = AnalysisConfig{};
    out.bind = {{"sound.ambience", {"sound", "ambience.bed"}},
                {"sound.sfx", {"sound", "sfx.*"}},
                {"sound.music", {"sound", "music.state"}},
                {"look.preset", {"look", "preset"}}};
    ConfigReader     read(findings);
    jsonm::JsonValue root;
    if (!detail::parse_object(json, kMaxConfigBytes, root)) {
        read.fail("", "not a JSON object (or larger than 1 MiB)");
        return false;
    }
    const std::string schema = detail::string_member(root, "schema");
    if (schema != "ergo-situation-analysis-v1") {
        read.fail("schema", "is '" + schema + "', expected ergo-situation-analysis-v1");
        return false;
    }
    read.path(root, "trace", true, out.trace);
    read.path(root, "cards", true, out.cards);
    read.path(root, "answers", false, out.answers);
    read.path(root, "vocabulary", true, out.vocabulary);
    read.path(root, "situation", true, out.situation);
    read.path(root, "out", false, out.out);
    read.path(root, "expected", false, out.expected);
    read.number(root, "confidence", 0.0, 1.0, out.confidence);
    out.has_min_length = read.length(root, "min_length", out.min_length);
    if (const jsonm::JsonValue* accept = root.find("accept")) {
        read.number(*accept, "inside", 0.0, 1.0, out.accept_inside);
        read.number(*accept, "outside", 0.0, 1.0, out.accept_outside);
    }
    read.names(root, "markers", "markers", out.markers);
    read.names(root, "license", "license", out.license);
    bool bad = false;
    detail::int_member(root, "priority", -1000000, 1000000, out.priority, bad);
    if (bad) read.fail("priority", "must be a whole number in -1000000..1000000");
    read_layers(read, root, out);
    read_bind(read, root, out);
    return read.ok();
}

} // namespace ergo::situation
