#include "situation_files.h"

#include "../common/file_io.h"
#include "../common/safe_path.h"

#include <algorithm>
#include <atomic>
#include <system_error>

namespace ergo::studio::plugins::situation {
namespace fs = std::filesystem;

namespace {

/// Entries one walk looks at before it gives up (a profile may point at a very large asset tree).
constexpr std::size_t kMaxWalked = 50000;

bool ends_with(const std::string& text, const std::string& suffix) {
    return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

} // namespace

bool write_replacing(const fs::path& file, const std::string& text, std::string& err) {
    static std::atomic<unsigned> serial{0};
    fs::path temp = file;
    temp += ".tmp" + std::to_string(++serial);
    if (!write_text_file(temp, text, err)) return false;
    std::error_code ec;
    fs::rename(temp, file, ec);
    if (!ec) return true;
    err = "cannot replace " + file.u8string() + ": " + ec.message();
    fs::remove(temp, ec);
    return false;
}

CandidateFiles list_candidates(const fs::path& root, const std::string& suffix, const std::string& query,
                               std::size_t max) {
    CandidateFiles  out;
    std::error_code ec;
    if (root.empty() || !fs::is_directory(root, ec)) return out;
    std::size_t walked = 0;
    for (fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && it != end; it.increment(ec)) {
        if (++walked > kMaxWalked) {
            out.truncated = true;
            break;
        }
        if (it->is_symlink(ec)) {
            if (it->is_directory(ec)) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec)) continue;
        const std::string rel = relative_slash(root, it->path());
        if (!ends_with(rel, suffix) || (!query.empty() && rel.find(query) == std::string::npos)) continue;
        out.files.push_back(rel);
    }
    std::sort(out.files.begin(), out.files.end());
    if (out.files.size() > max) {
        out.files.resize(max);
        out.truncated = true;
    }
    return out;
}

} // namespace ergo::studio::plugins::situation
