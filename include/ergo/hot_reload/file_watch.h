#pragma once
/// FileWatch — tells when a file the host depends on (a module build output, a tuning JSON) has changed and
/// stopped changing. Polling, no OS watcher: the host calls poll() once per frame or so, outside the tick.
///
/// A linker or an editor writes a file in several steps, and loading it half-written fails or, worse,
/// succeeds with garbage. poll() therefore reports a change only once the file's (mtime, size) has stayed
/// the same for `settle_polls` consecutive polls after it moved.
#include <cstdint>
#include <filesystem>

namespace ergo::hot_reload {

class FileWatch {
public:
    /// `settle_polls` = how many unchanged polls a new (mtime, size) needs before it counts (0 = report at once).
    explicit FileWatch(std::filesystem::path file, std::uint32_t settle_polls = 2);

    /// True once per settled change. The state of the file at construction is the baseline (no report).
    /// A deletion is not reported (there is nothing to load); the file appearing again is.
    bool poll();

    [[nodiscard]] const std::filesystem::path& file() const noexcept { return file_; }

private:
    struct Stamp {
        bool                            exists = false;
        std::filesystem::file_time_type mtime{};
        std::uintmax_t                  size = 0;
        bool operator==(const Stamp& o) const noexcept {
            return exists == o.exists && mtime == o.mtime && size == o.size;
        }
        bool operator!=(const Stamp& o) const noexcept { return !(*this == o); }
    };
    Stamp read_stamp() const;

    std::filesystem::path file_;
    std::uint32_t         settle_polls_;
    Stamp                 reported_;   ///< the last state reported (or the baseline)
    Stamp                 candidate_;  ///< the state being watched settle
    std::uint32_t         stable_ = 0; ///< polls the candidate has stayed the same
};

} // namespace ergo::hot_reload
