#pragma once
/// File work of the situation plugin: a write that never leaves a half written file, and the
/// list of files under a root that the tab offers as candidates.
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

namespace ergo::studio::plugins::situation {

/// Write `text` to a temporary file beside `file`, then move it over `file`. A reader sees the
/// old content or the new one, never a part. Missing parent folders are created. False with `err`.
bool write_replacing(const std::filesystem::path& file, const std::string& text, std::string& err);

/// What list_candidates() found.
struct CandidateFiles {
    std::vector<std::string> files;       ///< relative to the root, '/' separators, sorted
    bool                     truncated = false;   ///< more matched than `max`, or the walk was cut short
};

/// The regular files under `root` whose relative path ends with `suffix` ("" = any) and contains
/// `query` ("" = any), at most `max`. Links are not followed and not listed.
CandidateFiles list_candidates(const std::filesystem::path& root, const std::string& suffix, const std::string& query,
                               std::size_t max);

} // namespace ergo::studio::plugins::situation
