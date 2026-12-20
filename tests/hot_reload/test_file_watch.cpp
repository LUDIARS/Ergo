#include "ergo/hot_reload/file_watch.h"

#include <chrono>

#include "gtest/gtest.h"
#include "temp_dir.h"

using ergo::hot_reload::FileWatch;
using ergo_hot_reload_test::TempDir;
using ergo_hot_reload_test::write_text;

namespace {

// Writes `text` and pins the mtime to `base + seconds`, so the test does not depend on the clock's resolution.
void write_at(const std::filesystem::path& file, const std::string& text, int seconds) {
    static const auto base = std::filesystem::file_time_type::clock::now() - std::chrono::hours(1);
    write_text(file, text);
    std::filesystem::last_write_time(file, base + std::chrono::seconds(seconds));
}

} // namespace

TEST(HotFileWatch, TheInitialStateIsTheBaseline) {
    const TempDir dir("watch_baseline");
    const auto file = dir / "game.dll";
    write_at(file, "v1", 0);
    FileWatch watch(file, 0);
    EXPECT_FALSE(watch.poll());
    EXPECT_FALSE(watch.poll());
}

TEST(HotFileWatch, ReportsAChangeOnceWithoutSettling) {
    const TempDir dir("watch_once");
    const auto file = dir / "game.dll";
    write_at(file, "v1", 0);
    FileWatch watch(file, 0);
    write_at(file, "v2-longer", 10);
    EXPECT_TRUE(watch.poll());
    EXPECT_FALSE(watch.poll());
}

TEST(HotFileWatch, WaitsUntilTheFileStopsChanging) {
    const TempDir dir("watch_settle");
    const auto file = dir / "game.dll";
    write_at(file, "v1", 0);
    FileWatch watch(file, 2);

    write_at(file, "partial", 10);
    EXPECT_FALSE(watch.poll());       // moved: settle count restarts
    write_at(file, "partial-more", 11);
    EXPECT_FALSE(watch.poll());       // still moving
    EXPECT_FALSE(watch.poll());       // unchanged 1
    EXPECT_TRUE(watch.poll());        // unchanged 2: settled
    EXPECT_FALSE(watch.poll());
}

TEST(HotFileWatch, AChangeBackToTheReportedStateIsNotReported) {
    const TempDir dir("watch_back");
    const auto file = dir / "game.dll";
    write_at(file, "v1", 0);
    FileWatch watch(file, 1);
    write_at(file, "v2-longer", 10);
    EXPECT_FALSE(watch.poll());
    write_at(file, "v1", 0);           // back to the baseline before it settled
    EXPECT_FALSE(watch.poll());
    EXPECT_FALSE(watch.poll());
}

TEST(HotFileWatch, DeletionIsSilentAndTheReturnIsReported) {
    const TempDir dir("watch_delete");
    const auto file = dir / "game.dll";
    write_at(file, "v1", 0);
    FileWatch watch(file, 0);
    std::filesystem::remove(file);
    EXPECT_FALSE(watch.poll());
    write_at(file, "v1", 0);            // the same content and time as before: still a new arrival
    EXPECT_TRUE(watch.poll());
}

TEST(HotFileWatch, AFileThatDoesNotExistYetIsReportedWhenItAppears) {
    const TempDir dir("watch_missing");
    const auto file = dir / "config.json";
    FileWatch watch(file, 0);
    EXPECT_FALSE(watch.poll());
    write_at(file, "{}", 5);
    EXPECT_TRUE(watch.poll());
}
