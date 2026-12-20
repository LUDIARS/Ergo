#pragma once
/// ConfigStore — live tuning values for a hot module (ErgoHostApi.config_number).
///
/// The source is a flat JSON object of numbers ({"gravity": -30, "jump_speed": 12.5}); booleans count as 0 / 1
/// and other values are ignored. Like a module, a new configuration is staged outside the tick and applied
/// at the tick boundary, so every call within one tick sees the same values. A file that does not parse is
/// refused and the current values stay.
#include <cstddef>
#include <filesystem>
#include <map>
#include <optional>
#include <string>

namespace ergo::hot_reload {

class ConfigStore {
public:
    using Values = std::map<std::string, double>;

    /// Largest configuration file read (a tuning file, not a data set).
    static constexpr std::size_t kMaxFileBytes = 1u << 20;

    /// Parse `json` into `out`. False (and `error` set) unless it is a JSON object.
    static bool parse(const std::string& json, Values& out, std::string& error);

    /// Parse `json` and stage it for the next apply_pending(). False with `error` set when it does not parse.
    bool stage_text(const std::string& json, std::string& error);
    /// Read `file` and stage it. False with `error` set when it cannot be read or does not parse.
    bool stage_file(const std::filesystem::path& file, std::string& error);

    /// Tick boundary: the staged values replace the current ones. True when something was applied.
    bool apply_pending();

    [[nodiscard]] bool has_pending() const noexcept { return pending_.has_value(); }
    [[nodiscard]] double number(const std::string& key, double fallback) const;
    [[nodiscard]] const Values& values() const noexcept { return current_; }

private:
    Values                current_;
    std::optional<Values> pending_;
};

} // namespace ergo::hot_reload
