#pragma once
/// What a project is for (its "domain": lesson, game, cglive, ...) and the plugin set
/// that domain uses (spec/plan/2026-11-23-ergo-curation-and-data-tables.md §2).
///
/// A domain is data, not code: one JSON file per domain, read from
///   <exe dir>/domains/*.json        (the ones shipped with the Studio)
///   <studio home>/domains/*.json    (this machine's own; a same id replaces the shipped one)
///   <each ERGO_PLUGIN_DIR>/*.domain.json   (a plugin pack's own domains)
/// A file:
///   {
///     "id":      "game",
///     "title":   "ゲーム開発",
///     "extends": ["base"],                          (optional; other domains whose plugins it includes)
///     "plugins": ["assets", "play", "tuning"],      (plugin ids)
///     "intake":  [ { ...check... } ]                (optional; the intake's checks)
///   }
/// No domain is special to the code: a new one is a new file.
#include "ergo/common/json_min.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::project {

struct DomainDefinition {
    std::string                    id;
    std::string                    title;
    std::vector<std::string>       extends;
    std::vector<std::string>       plugins;
    common::jsonm::JsonValue       intake;   ///< the raw "intake" array (null when absent)
    std::filesystem::path          source;   ///< the file it came from
};

struct DomainSet {
    std::vector<DomainDefinition> domains;   ///< in the order read; ids are unique
    std::vector<std::string>      errors;    ///< "<file>: why" for each unusable file

    const DomainDefinition* find(const std::string& id) const;
};

/// Reads one domain file's text (pure). Ids and plugin ids are [a-z0-9_-]+ (plugin ids may
/// also hold '/' for pack ids such as "ludiars/acstage").
std::optional<DomainDefinition> parse_domain(const std::string& text, const std::filesystem::path& file,
                                             std::string& err);

/// One folder of domain files: every file whose name ends with `suffix` (".json" or ".domain.json").
struct DomainFolder {
    std::filesystem::path dir;
    std::string           suffix;
};

/// Reads the folders in order. A later folder's domain replaces an earlier one with the same id
/// (the machine's own over the shipped ones); two files with the same id in one folder are an error
/// and the second is dropped. A missing folder is not an error.
DomainSet load_domains(const std::vector<DomainFolder>& folders);

/// The folders to read for a Studio: <exe dir>/domains, <home>/domains, then each folder of
/// `plugin_dirs` (separated by ';') for *.domain.json.
std::vector<DomainFolder> studio_domain_folders(const std::filesystem::path& exe_dir, const std::filesystem::path& home,
                                                const std::string& plugin_dirs);

/// `root` and the domains it extends, depth first with parents before children, each once.
/// Loops and unknown parents are cut and described in `notes`.
std::vector<const DomainDefinition*> domain_chain(const DomainSet& domains, const DomainDefinition& root,
                                                  std::vector<std::string>& notes);

/// The plugins a project uses.
struct PluginPlan {
    /// False: no curation (no domain and no "plugins" in the profile, or an unknown domain) — every
    /// loaded plugin is used, as before domains existed.
    bool                     curated = false;
    std::string              domain;    ///< the domain asked for ("" = none)
    std::vector<std::string> wanted;    ///< the domain's plugins (with extends) then the profile's, no repeats
    std::vector<std::string> enabled;   ///< wanted and loaded, in load order
    std::vector<std::string> missing;   ///< wanted but not loaded (a pack to install, or a typo)
    std::vector<std::string> notes;     ///< why curation is off, cycles in extends, ...
};

/// Pure: the domain's plugin set (following "extends", each domain once) plus `profile_plugins`,
/// against the plugins this Studio loaded (`loaded`, in load order).
PluginPlan plan_plugins(const DomainSet& domains, const std::string& domain,
                        const std::vector<std::string>& profile_plugins, const std::vector<std::string>& loaded);

/// {curated, domain, wanted, enabled, missing, notes} for the launcher's API.
common::jsonm::JsonValue plan_json(const PluginPlan& plan);

} // namespace ergo::studio::project
