#include "gtest/gtest.h"

#include "ergo/figure/figure_watch.h"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;
using ergo::figure::FigureWatch;

namespace {

struct Folder {
    fs::path path;
    explicit Folder(const char* tag) : path(fs::temp_directory_path() / ("ergo_figure_watch_" + std::string(tag) + "_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))) { fs::create_directories(path); }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
    fs::path write(const std::string& name, const std::string& text, int age_seconds) const {
        const fs::path p = path / name;
        std::ofstream(p, std::ios::binary) << text;
        fs::last_write_time(p, fs::file_time_type::clock::now() - std::chrono::seconds(age_seconds));
        return p;
    }
};

}  // namespace

TEST(FigureWatch, WaitsUntilTheFileStopsChanging) {
    const Folder d("still");
    d.write("hero.ergofig", "half", 10);
    FigureWatch w(d.path.u8string());
    std::string file;
    EXPECT_FALSE(w.poll(file));
    d.write("hero.ergofig", "half and more", 9);
    EXPECT_FALSE(w.poll(file));  // まだ大きくなっている
    EXPECT_TRUE(w.poll(file));
    EXPECT_FALSE(w.poll(file));  // 同じ物は 1 度だけ
}

TEST(FigureWatch, PicksTheNewestOfTheNamedModel) {
    const Folder d("newest");
    d.write("hero.ergofig", "a", 30);
    d.write("hero (1).ergofig", "b", 20);
    d.write("other.ergofig", "c", 5);
    d.write("hero.txt", "d", 1);
    FigureWatch w(d.path.u8string(), "hero");
    std::string file;
    w.poll(file);
    ASSERT_TRUE(w.poll(file));
    EXPECT_EQ(fs::u8path(file).filename().u8string(), "hero (1).ergofig");
    d.write("hero (2).ergofig", "e", 1);
    EXPECT_FALSE(w.poll(file));
    ASSERT_TRUE(w.poll(file));
    EXPECT_EQ(fs::u8path(file).filename().u8string(), "hero (2).ergofig");
}

TEST(FigureWatch, ReadsFigFilesLikeErgofig) {
    const Folder d("fig");
    d.write("hero.fig", "EFIG a", 30);
    d.write("hero (1).fig", "EFIG b", 20);
    FigureWatch w(d.path.u8string(), "hero");
    std::string file;
    w.poll(file);
    ASSERT_TRUE(w.poll(file));
    EXPECT_EQ(fs::u8path(file).filename().u8string(), "hero (1).fig");
    d.write("hero.ergofig", "EFIG c", 10);  // 名前の終わりが違っても、 新しいほう
    w.poll(file);
    ASSERT_TRUE(w.poll(file));
    EXPECT_EQ(fs::u8path(file).filename().u8string(), "hero.ergofig");
    EXPECT_TRUE(w.take_ignored().empty());
}

TEST(FigureWatch, SkipsFigFilesOfOtherPrograms) {
    const Folder d("foreign");
    d.write("hero.fig", "EFIG a", 30);
    d.write("hero (1).fig", "MATLAB 5.0", 5);  // 新しいが、 別のソフトの物
    d.write("hero (2).fig", "EF", 1);          // まだ決められない
    FigureWatch w(d.path.u8string(), "hero");
    std::string file;
    w.poll(file);
    EXPECT_TRUE(w.take_ignored().empty());  // 書いている途中かもしれない
    ASSERT_TRUE(w.poll(file));
    EXPECT_EQ(fs::u8path(file).filename().u8string(), "hero.fig");
    const auto ignored = w.take_ignored();
    ASSERT_EQ(ignored.size(), 1u);
    EXPECT_EQ(fs::u8path(ignored[0]).filename().u8string(), "hero (1).fig");
    EXPECT_FALSE(w.poll(file));
    EXPECT_TRUE(w.take_ignored().empty());  // 知らせるのは 1 度
}

TEST(FigureWatch, MissingFilesAreQuiet) {
    FigureWatch w("/no/such/place.ergofig");
    std::string file;
    EXPECT_FALSE(w.poll(file));
    EXPECT_FALSE(FigureWatch().poll(file));
}
