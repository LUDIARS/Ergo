// live_review_demo: settings from the environment.
#include "demo_settings.h"

#include <filesystem>
#include <string>
#include <system_error>

namespace lr_demo {

namespace {

// UTF-8 text <-> path in C++17 and C++20 (u8path / u8string are deprecated or change type in C++20).
std::filesystem::path path_of(const std::string& utf8) {
#if defined(__cpp_char8_t)
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
#else
    return std::filesystem::u8path(utf8);
#endif
}

std::string text_of(const std::filesystem::path& path) {
    const auto u8 = path.u8string();
    return std::string(u8.begin(), u8.end());
}

std::vector<std::string> windows_fonts(const std::string& windir) {
    if (windir.empty()) return {};
    const std::string dir = windir + "/Fonts/";
    // Japanese TrueType collections first (§16.5), then a Latin TrueType font.
    return {dir + "YuGothM.ttc", dir + "meiryo.ttc", dir + "msgothic.ttc", dir + "BIZ-UDGothicR.ttc", dir + "arial.ttf"};
}

} // namespace

std::map<std::string, std::string> parse_pairs(const std::string& text) {
    std::map<std::string, std::string> out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::string item  = text.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        const std::size_t eq    = item.find('=');
        if (eq != std::string::npos && eq > 0 && eq + 1 < item.size()) out[item.substr(0, eq)] = item.substr(eq + 1);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}

std::string first_existing(const std::vector<std::string>& candidates) {
    for (const auto& path : candidates) {
        std::error_code ec;
        if (std::filesystem::is_regular_file(path_of(path), ec)) return path;
    }
    return {};
}

DemoSettings read_settings(const std::function<std::string(const char*)>& env) {
    DemoSettings s;
    auto& c         = s.config;
    c.enabled       = true;
    c.app_name      = "live_review_demo";
    c.app_build     = "dev";
    c.engine        = "ergo";
    c.send_layout   = true;  // acceptance 10 / 11: layout annotations go to Praeforma
    c.praeforma_url = env("PRAEFORMA_URL");
    c.project_id    = env("LIVE_REVIEW_DEMO_PROJECT");
    c.token         = env("LIVE_REVIEW_DEMO_TOKEN");  // memory only, never printed
    c.storage_dir   = env("LIVE_REVIEW_DEMO_STORAGE");
    if (c.storage_dir.empty()) {
        std::error_code ec;
        const auto tmp = std::filesystem::temp_directory_path(ec);
        c.storage_dir  = ec ? std::string("live_review_demo") : text_of(tmp / "ergo_live_review_demo");
    }
    c.font_path = env("LIVE_REVIEW_DEMO_FONT");
    if (c.font_path.empty()) c.font_path = first_existing(windows_fonts(env("WINDIR")));

    s.scene.layout_id = env("LIVE_REVIEW_DEMO_LAYOUT_ID");
    s.scene.frame_id  = env("LIVE_REVIEW_DEMO_FRAME_ID");
    s.scene.name      = "live_review_demo";
    s.pf_ids          = parse_pairs(env("LIVE_REVIEW_DEMO_PF_IDS"));

    if (c.praeforma_url.empty()) s.notes.push_back("PRAEFORMA_URL is not set: submitting stays in the outbox");
    if (c.project_id.empty()) s.notes.push_back("LIVE_REVIEW_DEMO_PROJECT is not set: submitting is refused");
    if (s.scene.layout_id.empty()) {
        s.notes.push_back("LIVE_REVIEW_DEMO_LAYOUT_ID is not set: Praeforma cannot link the layout to a scene");
    }
    if (c.font_path.empty()) s.notes.push_back("no font: set LIVE_REVIEW_DEMO_FONT (the UI is not drawn without one)");
    return s;
}

} // namespace lr_demo
