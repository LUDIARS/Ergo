// The BGM lab (spec/feature/tool/bgm_lab.md): the page, the project's songs and the saved voicings.
#include "plugins/bgm_lab/bgm_lab_plugin.h"

#include "ergo/studio/host/plugin.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <regex>
#include <string>

using namespace ergo::studio;
using namespace ergo::studio::plugins;

namespace {

net::HttpRequest request(const std::string& method, const std::string& sub, const std::string& body = {}) {
    net::HttpRequest r;
    r.method = method;
    r.path = "/bgm_lab" + sub;
    r.target = r.path;
    r.headers["host"] = "127.0.0.1:5170";
    if (!body.empty()) r.headers["content-type"] = "application/json";
    r.body = body;
    return r;
}

struct Folder {
    std::filesystem::path dir;
    explicit Folder(const char* name) : dir(std::filesystem::temp_directory_path() / name) {
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
    }
    ~Folder() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
    void write(const char* name, const std::string& text) const { std::ofstream(dir / name, std::ios::binary) << text; }
};

const host::LogFn kQuiet = [](const std::string&, const std::string&) {};

} // namespace

TEST(StudioBgmLab, ServesThePageUnderItsPolicy) {
    bgm_lab::BgmLabPlugin plugin({}, kQuiet);
    EXPECT_EQ(plugin.info().id, "bgm_lab");
    const auto page = plugin.handle(request("GET", "/"), "/");
    EXPECT_EQ(page.status, 200);
    EXPECT_EQ(page.headers.at("content-security-policy"), bgm_lab::page_csp());
    EXPECT_EQ(page.body.find(" style="), std::string::npos);
    EXPECT_FALSE(std::regex_search(page.body, std::regex("https?://")));
    EXPECT_FALSE(std::regex_search(page.body, std::regex("<script>")));
    for (const char* sub : {"/bgm.css", "/app.js", "/engine.js"}) EXPECT_EQ(plugin.handle(request("GET", sub), sub).status, 200);
    EXPECT_EQ(plugin.handle(request("GET", "/tones.json"), "/tones.json").status, 404);
    EXPECT_EQ(plugin.handle(request("PUT", "/"), "/").status, 405);
    EXPECT_EQ(plugin.handle(request("GET", "/api/tones"), "/api/tones").status, 405);
}

TEST(StudioBgmLab, SaysWhenNoFolderIsSet) {
    bgm_lab::BgmLabPlugin plugin({}, kQuiet);
    EXPECT_EQ(plugin.handle(request("GET", "/songs.json"), "/songs.json").status, 404);
    EXPECT_EQ(plugin.handle(request("POST", "/api/tones", "{}"), "/api/tones").status, 503);
}

TEST(StudioBgmLab, SavesVoicingsAndPutsThemIntoTheSongs) {
    Folder f("ergo_bgm_lab_save");
    f.write("songs.json", "{\"title\":\"T\"}");
    bgm_lab::BgmLabPlugin plugin(f.dir, kQuiet);
    const std::string tones = "{\"MusicBox\":{\"partial_db\":[0,-6,3,0,0,0,0,0],\"ring\":1.5}}";
    EXPECT_EQ(plugin.handle(request("POST", "/api/tones", tones), "/api/tones").status, 200);
    const auto res = plugin.handle(request("GET", "/songs.json"), "/songs.json");
    ASSERT_EQ(res.status, 200);
    JsonValue v;
    ASSERT_TRUE(ergo::common::jsonm::parse(res.body, v));
    EXPECT_NE(field(v, "title"), nullptr);
    ASSERT_NE(field(v, "saved"), nullptr);
    const JsonValue* box = field(*field(v, "saved"), "MusicBox");
    ASSERT_NE(box, nullptr);
    EXPECT_DOUBLE_EQ(field(*box, "ring")->as_number(), 1.5);
}

TEST(StudioBgmLab, RefusesWhatIsNotAVoicing) {
    Folder f("ergo_bgm_lab_refuse");
    f.write("songs.json", "{\"title\":\"T\"}");
    bgm_lab::BgmLabPlugin plugin(f.dir, kQuiet);
    for (const char* bad : {"[]", "{\"a\":1}", "{\"a\":{\"b\":\"text\"}}", "{\"a\":{\"b\":[1,2,3,4,5,6,7,8,9]}}", "{\"a\":{\"b\":{}}}", "{"}) {
        EXPECT_EQ(plugin.handle(request("POST", "/api/tones", bad), "/api/tones").status, 400);
    }
    auto foreign = request("POST", "/api/tones", "{}");
    foreign.headers["origin"] = "https://example.com";
    EXPECT_EQ(plugin.handle(foreign, "/api/tones").status, 403);
    EXPECT_FALSE(std::filesystem::exists(f.dir / "tones.json"));
    f.write("tones.json", "{\"a\":\"</script>\"}");  // damaged by hand: ignored
    const auto res = plugin.handle(request("GET", "/songs.json"), "/songs.json");
    EXPECT_NE(res.body.find("\"saved\":{}"), std::string::npos);
}
