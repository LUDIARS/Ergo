#pragma once

/// AnalysisConfig - which files one analysis reads and by which facts each layer is cut
/// (schema ergo-situation-analysis-v1; spec/feature/module/situation_observe.md).

#include "ergo/situation/finding.h"
#include "ergo/situation/value.h"

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

/// How one layer is cut and what is drafted from it.
struct LayerRule {
    std::string              layer;
    std::vector<std::string> facts;             // "obs.*" (known_observed_facts()) and host facts
    std::vector<std::string> condition_facts;   // empty: the host facts of `facts`, else every host fact
    /// Values that mean "nothing is going on" per fact; a fact not listed has "none" and false.
    std::map<std::string, std::vector<Value>> idle;
    bool                     has_min_length = false;
    std::uint64_t            min_length     = 0;
    std::vector<std::string> assets;            // asset kinds drafted from this layer
};

struct AssetBind {
    std::string channel;
    std::string key;
};

struct AnalysisConfig {
    // Paths relative to the analysis root.
    std::string trace, cards, answers, vocabulary, situation;
    std::string out      = "out";
    std::string expected = "expected";

    double                           confidence     = 0.5;   // observations below it are not used
    bool                             has_min_length = false; // else twice the trace's interval
    std::uint64_t                    min_length     = 0;
    double                           accept_inside  = 0.9;   // a condition must hold this often inside ...
    double                           accept_outside = 0.1;   // ... and at most this often outside
    std::vector<std::string>         markers;                // empty: every mark of the trace, by name
    std::vector<LayerRule>           layers;
    int                              priority = 10;
    std::vector<std::string>         license  = {"owned", "cc0"};
    std::map<std::string, AssetBind> bind;                   // by asset kind; "*" in a key is the word
};

/// The facts observation cards give: obs.place obs.time obs.weather obs.activity obs.indoor
/// obs.light.level obs.light.tone obs.tension. `ui` gives none: a menu must not end a situation.
const std::vector<std::string>& known_observed_facts();

/// The asset kinds that can be drafted from cards.
const std::vector<std::string>& draftable_asset_kinds();

/// Parse the settings. False with CFG-C01 findings when they cannot be used.
bool parse_analysis_config(std::string_view json, AnalysisConfig& out, std::vector<Finding>& findings);

} // namespace ergo::situation
