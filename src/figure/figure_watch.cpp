#include "ergo/figure/figure_watch.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace ergo::figure {

namespace fs = std::filesystem;

namespace {
enum class Kind { Ours, Foreign, Unknown };
/// 先頭の 4 文字で見分ける。 まだ 4 文字に足りない、 開けない物は決めない。
Kind kind_of(const fs::path& p) {
    char head[4] = {};
    std::ifstream in(p, std::ios::binary);
    if (!in.read(head, 4)) return Kind::Unknown;
    return std::memcmp(head, "EFIG", 4) == 0 ? Kind::Ours : Kind::Foreign;
}
}  // namespace

FigureWatch::FigureWatch(std::string path, std::string prefix) : path_(std::move(path)), prefix_(std::move(prefix)) {}

bool FigureWatch::look(Seen& out, std::vector<Seen>& foreign) const {
    std::error_code ec;
    const fs::path  root = fs::u8path(path_);
    bool            found = false;
    const auto take = [&](const fs::path& p, bool check) {
        std::error_code e;
        const auto size = fs::file_size(p, e);
        if (e || size == 0) return;
        const auto time = fs::last_write_time(p, e);
        if (e) return;
        Seen s{p.u8string(), size, static_cast<std::int64_t>(time.time_since_epoch().count())};
        if (check) {
            const Kind kind = kind_of(p);
            if (kind == Kind::Foreign) foreign.push_back(std::move(s));
            if (kind != Kind::Ours) return;
        }
        // 同じ時刻なら名前の順。 見るたびに入れ替わらないように
        if (!found || s.time > out.time || (s.time == out.time && s.file > out.file)) out = std::move(s);
        found = true;
    };
    if (fs::is_directory(root, ec)) {
        for (fs::directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
            const fs::path& p = it->path();
            const bool fig = p.extension() == ".fig";
            if ((fig || p.extension() == ".ergofig") && p.filename().u8string().compare(0, prefix_.size(), prefix_) == 0) take(p, fig);
        }
    } else {
        take(root, false);
    }
    return found;
}

bool FigureWatch::poll(std::string& changed) {
    if (path_.empty()) return false;
    Seen now;
    std::vector<Seen> foreign;
    const bool found = look(now, foreign);
    // 書いている途中の物を別のソフトの物と言わないよう、 2 回続けて同じだった時に知らせる
    const auto has = [](const std::vector<Seen>& list, const Seen& s) { return std::find(list.begin(), list.end(), s) != list.end(); };
    for (const Seen& s : foreign)
        if (has(foreign_, s) && !has(told_, s)) { ignored_.push_back(s.file); told_.push_back(s); }
    foreign_ = std::move(foreign);
    if (!found) return false;
    const bool still = now == last_;
    last_ = now;
    if (!still || now == given_) return false;
    given_  = now;
    changed = now.file;
    return true;
}

std::vector<std::string> FigureWatch::take_ignored() { return std::exchange(ignored_, {}); }

}  // namespace ergo::figure
