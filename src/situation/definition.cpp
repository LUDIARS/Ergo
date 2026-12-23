#include "ergo/situation/definition.h"

#include "ergo/situation/finding.h"

namespace ergo::situation {

const Definition* Set::find_definition(const std::string& id) const {
    for (const Definition& def : definitions) {
        if (def.id == id) return &def;
    }
    return nullptr;
}

const KeyDef* Set::find_key(const std::string& key) const {
    for (const KeyDef& def : keys) {
        if (def.key == key) return &def;
    }
    return nullptr;
}

const FactDef* Set::find_fact(const std::string& fact) const {
    for (const FactDef& def : facts) {
        if (def.fact == fact) return &def;
    }
    return nullptr;
}

const StageRecipe* Set::find_stage(const std::string& id) const {
    for (const StageRecipe& recipe : stages) {
        if (recipe.id == id) return &recipe;
    }
    return nullptr;
}

int Set::layer_index(const std::string& id) const {
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (layers[i].id == id) return static_cast<int>(i);
    }
    return -1;
}

bool is_valid_key_name(std::string_view key) {
    if (key.empty() || key.size() > 96) return false;
    for (const char c : key) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
        if (!ok) return false;
    }
    return true;
}

const char* to_string(Unit unit) { return unit == Unit::Page ? "page" : "tick"; }

const char* to_string(Blend blend) { return blend == Blend::Linear ? "linear" : "step"; }

const char* to_string(Apply apply) {
    switch (apply) {
        case Apply::Frame:   return "frame";
        case Apply::Swap:    return "swap";
        case Apply::Rebuild: return "rebuild";
    }
    return "frame";
}

bool has_errors(const std::vector<Finding>& findings) {
    for (const Finding& finding : findings) {
        if (finding.severity == Severity::Error) return true;
    }
    return false;
}

const char* to_string(Severity severity) { return severity == Severity::Error ? "error" : "warning"; }

} // namespace ergo::situation
