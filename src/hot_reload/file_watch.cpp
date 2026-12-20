#include "ergo/hot_reload/file_watch.h"

#include <system_error>
#include <utility>

namespace ergo::hot_reload {

FileWatch::FileWatch(std::filesystem::path file, std::uint32_t settle_polls)
    : file_(std::move(file)), settle_polls_(settle_polls) {
    reported_  = read_stamp();
    candidate_ = reported_;
}

FileWatch::Stamp FileWatch::read_stamp() const {
    Stamp stamp;
    std::error_code ec;
    if (!std::filesystem::is_regular_file(file_, ec) || ec) return stamp;
    const auto mtime = std::filesystem::last_write_time(file_, ec);
    if (ec) return stamp;
    const auto size = std::filesystem::file_size(file_, ec);
    if (ec) return stamp;
    stamp.exists = true;
    stamp.mtime  = mtime;
    stamp.size   = size;
    return stamp;
}

bool FileWatch::poll() {
    const Stamp now = read_stamp();
    if (now != candidate_) {  // still moving: restart the settle count on the new state
        candidate_ = now;
        stable_    = 0;
    } else if (stable_ < settle_polls_) {
        ++stable_;
    }
    if (candidate_ == reported_ || stable_ < settle_polls_) return false;
    reported_ = candidate_;
    return candidate_.exists;  // a deletion is taken in silently; the file coming back is the change
}

} // namespace ergo::hot_reload
