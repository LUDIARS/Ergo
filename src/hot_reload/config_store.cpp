#include "ergo/hot_reload/config_store.h"

#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

#include "ergo/common/json_min.h"

namespace ergo::hot_reload {

namespace jsonm = ergo::common::jsonm;

bool ConfigStore::parse(const std::string& json, Values& out, std::string& error) {
    jsonm::ParseLimits limits;
    limits.max_input_bytes = kMaxFileBytes;
    limits.max_depth       = 8;
    jsonm::JsonValue root;
    if (!jsonm::parse(json, root, limits)) {
        error = "configuration is not valid JSON";
        return false;
    }
    if (!root.is_object() || !root.o) {
        error = "configuration must be a JSON object";
        return false;
    }
    Values values;
    for (const auto& [key, value] : *root.o) {
        if (value.is_number())    values[key] = value.n;
        else if (value.is_bool()) values[key] = value.b ? 1.0 : 0.0;
    }
    out = std::move(values);
    return true;
}

bool ConfigStore::stage_text(const std::string& json, std::string& error) {
    Values values;
    if (!parse(json, values, error)) return false;
    pending_ = std::move(values);
    return true;
}

bool ConfigStore::stage_file(const std::filesystem::path& file, std::string& error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(file, ec);
    if (ec) {
        error = "cannot read " + file.string() + ": " + ec.message();
        return false;
    }
    if (size > kMaxFileBytes) {
        error = file.string() + " is larger than the configuration limit";
        return false;
    }
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        error = "cannot open " + file.string();
        return false;
    }
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return stage_text(text, error);
}

bool ConfigStore::apply_pending() {
    if (!pending_) return false;
    current_ = std::move(*pending_);
    pending_.reset();
    return true;
}

double ConfigStore::number(const std::string& key, double fallback) const {
    const auto it = current_.find(key);
    return it == current_.end() ? fallback : it->second;
}

} // namespace ergo::hot_reload
