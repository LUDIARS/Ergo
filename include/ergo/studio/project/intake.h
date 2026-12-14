#pragma once
/// The intake (spec/feature/tool/intake.md): what a project's domain expects to find in
/// the project's repository, checked read only, and the files the Studio can write for
/// the deterministic ones.
///
/// The checks are data, in each domain file's "intake" array (domain.h):
///   {
///     "id":     "studio-profile",
///     "title":  "Studio プロフィール",
///     "any_of": ["tools/studio_pack"],              relative paths; present when one exists.
///                                                   Empty (ai / external only): kept in another
///                                                   service, not checked here ("elsewhere")
///     "styles": ["cpp-ludiars", "unity"],           (optional) only for these project styles
///     "make":   "template" | "ai" | "external",     how a missing one gets made
///     "how":    "Revisor の ludiars-repo-bootstrap", (optional) who makes it, for ai / external
///     "files":  [ {"path": "...", "text": "..."} ]  (template only) what the Studio writes
///   }
/// In "path" and "text", {name} is the project's name, {slug} its name as a file name and
/// {style} its style. A domain's checks come after those of the domains it extends; a
/// later check with the same id replaces the earlier one.
#include "ergo/common/json_min.h"
#include "ergo/studio/project/domain.h"
#include "ergo/studio/project/project_style.h"

#include <filesystem>
#include <string>
#include <vector>

namespace ergo::studio::project {

struct IntakeFile {
    std::string path;   ///< relative to the project root, "/"-separated
    std::string text;
};

enum class IntakeMake { template_files, ai, external };

struct IntakeCheck {
    std::string              id;
    std::string              title;
    std::vector<std::string> any_of;
    std::vector<std::string> styles;   ///< empty: every style
    IntakeMake               make = IntakeMake::template_files;
    std::string              how;
    std::vector<IntakeFile>  files;
    std::string              domain;   ///< the domain it came from
};

/// Reads one domain's "intake" array. A bad entry is skipped and described in `errors`.
std::vector<IntakeCheck> parse_intake(const common::jsonm::JsonValue& array, const std::string& domain,
                                      std::vector<std::string>& errors);

/// The checks of `domain` and the domains it extends (parents first, same id replaced).
/// An unknown domain has no checks.
std::vector<IntakeCheck> intake_checks(const DomainSet& domains, const std::string& domain,
                                       std::vector<std::string>& errors);

enum class IntakeState {
    present,     ///< one of any_of exists
    creatable,   ///< missing, and the Studio can write it (make = template)
    missing,     ///< missing, made by AI (Cc) or by another service
    not_applicable,  ///< the check is for other styles
    elsewhere        ///< kept in another service (no any_of): shown with "how", not checked
};

struct IntakeItem {
    IntakeCheck check;
    IntakeState state = IntakeState::missing;
    std::string found;   ///< the any_of path that exists ("" when none)
};

struct IntakeProject {
    std::string name;
    std::string style;   ///< style_name() form
};

/// Pure: each check against the files under the project root.
std::vector<IntakeItem> inspect_intake(const std::vector<IntakeCheck>& checks, const FileProbe& probe,
                                       const IntakeProject& project);

/// The files to write for the creatable items whose id is in `ids` (all creatable items
/// when `ids` is empty), with {name} {slug} {style} filled in. A file that already exists
/// is left out. A path that leaves the root is left out and described in `errors`.
std::vector<IntakeFile> intake_files(const std::vector<IntakeItem>& items, const std::vector<std::string>& ids,
                                     const FileProbe& probe, const IntakeProject& project,
                                     std::vector<std::string>& errors);

/// Writes the files under `root`, creating folders, never replacing a file. Returns the
/// paths written; the others are described in `errors`.
std::vector<std::string> write_intake_files(const std::filesystem::path& root, const std::vector<IntakeFile>& files,
                                            std::vector<std::string>& errors);

const char* intake_state_name(IntakeState state);   ///< present / creatable / missing / not_applicable / elsewhere
const char* intake_make_name(IntakeMake make);      ///< template / ai / external

/// {id, title, domain, state, found, make, how, files: [path]} for each item.
common::jsonm::JsonValue intake_json(const std::vector<IntakeItem>& items);

} // namespace ergo::studio::project
