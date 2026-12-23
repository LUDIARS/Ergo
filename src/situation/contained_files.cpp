#include "contained_files.h"

#include "ergo/situation/stage_recipe.h"

#include <chrono>
#include <fstream>
#include <system_error>

namespace ergo::situation::detail {

namespace fs = std::filesystem;

bool resolve_under(const std::string& root, const std::string& relative, fs::path& out, std::string& err) {
    if (root.empty()) {
        err = "no root folder is set";
        return false;
    }
    if (!is_contained_relative_path(relative)) {
        err = "'" + relative + "' is not a path inside the root";
        return false;
    }
    std::error_code ec;
    const fs::path  base = fs::weakly_canonical(fs::u8path(root), ec);
    if (ec) {
        err = "the root folder cannot be resolved";
        return false;
    }
    const fs::path full = fs::weakly_canonical(base / fs::u8path(relative), ec);
    if (ec) {
        err = "'" + relative + "' cannot be resolved";
        return false;
    }
    // After following links the file must still be below the root, component by component.
    auto b = base.begin();
    auto f = full.begin();
    for (; b != base.end(); ++b, ++f) {
        if (f == full.end() || *f != *b) {
            err = "'" + relative + "' resolves outside the root";
            return false;
        }
    }
    if (f == full.end()) {
        err = "'" + relative + "' is the root itself";
        return false;
    }
    out = full;
    return true;
}

bool stat_file(const fs::path& path, FileStamp& out) {
    std::error_code ec;
    if (!fs::is_regular_file(path, ec) || ec) return false;
    out.size = fs::file_size(path, ec);
    if (ec) return false;
    const auto time = fs::last_write_time(path, ec);
    if (ec) return false;
    out.mtime = static_cast<long long>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(time.time_since_epoch()).count());
    return true;
}

bool read_text_file(const fs::path& path, std::size_t max_bytes, std::string& out, std::string& err) {
    FileStamp stamp;
    if (!stat_file(path, stamp)) {
        err = "the file does not exist";
        return false;
    }
    if (stamp.size > max_bytes) {
        err = "the file is larger than " + std::to_string(max_bytes) + " bytes";
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        err = "the file cannot be opened";
        return false;
    }
    out.resize(static_cast<std::size_t>(stamp.size));
    in.read(out.data(), static_cast<std::streamsize>(out.size()));
    if (static_cast<std::size_t>(in.gcount()) != out.size()) {
        err = "the file could not be read completely";
        return false;
    }
    return true;
}

} // namespace ergo::situation::detail
