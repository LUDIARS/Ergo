#include "ergo/figure/figure_watch.h"

#include <filesystem>
#include <system_error>
#include <utility>

namespace ergo::figure {

namespace fs = std::filesystem;

FigureWatch::FigureWatch(std::string path, std::string prefix) : path_(std::move(path)), prefix_(std::move(prefix)) {}

bool FigureWatch::look(Seen& out) const {
    std::error_code ec;
    const fs::path  root = fs::u8path(path_);
    bool            found = false;
    const auto take = [&](const fs::path& p) {
        std::error_code e;
        const auto size = fs::file_size(p, e);
        if (e || size == 0) return;
        const auto time = fs::last_write_time(p, e);
        if (e) return;
        Seen s{p.u8string(), size, static_cast<std::int64_t>(time.time_since_epoch().count())};
        // 同じ時刻なら名前の順。 見るたびに入れ替わらないように
        if (!found || s.time > out.time || (s.time == out.time && s.file > out.file)) out = std::move(s);
        found = true;
    };
    if (fs::is_directory(root, ec)) {
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path& p = it->path();
            if (p.extension() == ".ergofig" && p.filename().u8string().compare(0, prefix_.size(), prefix_) == 0) take(p);
        }
    } else {
        take(root);
    }
    return found;
}

bool FigureWatch::poll(std::string& changed) {
    Seen now;
    if (path_.empty() || !look(now)) return false;
    const bool still = now == last_;
    last_ = now;
    if (!still || now == given_) return false;
    given_  = now;
    changed = now.file;
    return true;
}

}  // namespace ergo::figure
