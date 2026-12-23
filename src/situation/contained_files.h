#pragma once

// Internal: files below one root folder, and nothing outside it. Staging (STG-INV-03), the trace
// writer and the analysis reach the file system through these.

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>

namespace ergo::situation::detail {

/// Size and modification time of a file: enough to tell "unchanged" without reading it.
struct FileStamp {
    std::uintmax_t size  = 0;
    long long      mtime = 0;

    bool operator==(const FileStamp& other) const { return size == other.size && mtime == other.mtime; }
};

/// Resolve `relative` under `root`. False with a reason when `root` is empty, the path is not a
/// contained relative path, or its real location (links followed) is outside `root`.
bool resolve_under(const std::string& root, const std::string& relative, std::filesystem::path& out,
                   std::string& err);

/// False when the file does not exist or is not a regular file.
bool stat_file(const std::filesystem::path& path, FileStamp& out);

/// Read a whole file of at most `max_bytes`.
bool read_text_file(const std::filesystem::path& path, std::size_t max_bytes, std::string& out, std::string& err);

} // namespace ergo::situation::detail
