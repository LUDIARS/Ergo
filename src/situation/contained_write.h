#pragma once

// Internal: writing below one root folder. The path rules are those of contained_files.h.

#include <string>
#include <string_view>

namespace ergo::situation::detail {

/// Write `bytes` to `relative` under `root`: into a temporary file next to it, which then replaces
/// the old file. Missing folders below the root are created; the root itself must exist. False
/// with a reason (and nothing written) for a path that leaves the root.
bool write_contained_file(const std::string& root, const std::string& relative, std::string_view bytes,
                          std::string& err);

} // namespace ergo::situation::detail
