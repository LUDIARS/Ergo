#pragma once
// live_review_demo: what the demo reads from the environment (README.md). Nothing about the Praeforma server
// is written in code: the URL, the project and the scene come from the environment.

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "ergo/live_review/config.h"
#include "ergo/live_review/types.h"

namespace lr_demo {

struct DemoSettings {
    ergo::live_review::Config          config;
    ergo::live_review::SceneRef        scene;
    std::map<std::string, std::string> pf_ids;  ///< target id → Pf element id (attrs.pfId)
    std::vector<std::string>           notes;   ///< one line each: what is missing for a real submission
};

/// `env(name)` returns the variable's value or "" (ergo::common::env_var in the demo, a table in --check).
DemoSettings read_settings(const std::function<std::string(const char*)>& env);

/// "a=b,c=d" → {a: b, c: d}; malformed pairs are skipped.
std::map<std::string, std::string> parse_pairs(const std::string& text);

/// The first readable font of `candidates` ("" when none).
std::string first_existing(const std::vector<std::string>& candidates);

} // namespace lr_demo
