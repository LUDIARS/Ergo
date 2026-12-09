// The procedural sound effect lab (spec/feature/tool/sfx_lab.md): the plugin
// serves its embedded page and nothing else.
#include "plugins/sfx_lab/sfx_lab_plugin.h"

#include "ergo/studio/host/plugin.h"

#include <gtest/gtest.h>

#include <regex>
#include <string>

using namespace ergo::studio;
using namespace ergo::studio::plugins;

namespace {

net::HttpRequest request(const std::string& method, const std::string& path) {
    net::HttpRequest r;
    r.method = method;
    r.path = path;
    r.target = path;
    r.headers["host"] = "127.0.0.1";
    return r;
}

net::HttpResponse get(sfx_lab::SfxLabPlugin& plugin, const std::string& sub) {
    return plugin.handle(request("GET", "/sfx_lab" + sub), sub);
}

} // namespace

TEST(SfxLab, InfoUsesAValidIdAndLogsTheBrowserAddress) {
    sfx_lab::SfxLabPlugin plugin;
    EXPECT_EQ(plugin.info().id, "sfx_lab");
    EXPECT_TRUE(host::is_valid_plugin_id(plugin.info().id));
    EXPECT_FALSE(host::is_reserved_plugin_id(plugin.info().id));
    EXPECT_EQ(host::expand_usage_hint(plugin.info().usage_hint, "127.0.0.1:5170"),
              "browser: http://127.0.0.1:5170/sfx_lab/");
}

TEST(SfxLab, ServesThePageWithItsCsp) {
    sfx_lab::SfxLabPlugin plugin;
    for (const char* sub : {"/", "/index.html"}) {
        const auto res = get(plugin, sub);
        EXPECT_EQ(res.status, 200);
        EXPECT_EQ(res.headers.at("content-type"), "text/html; charset=utf-8");
        EXPECT_EQ(res.headers.at("content-security-policy"), sfx_lab::page_csp());
        EXPECT_EQ(res.headers.at("x-frame-options"), "DENY");
        EXPECT_NE(res.body.find("<script src=\"dsp.js\"></script>"), std::string::npos);
        EXPECT_NE(res.body.find("<script src=\"app.js\"></script>"), std::string::npos);
        EXPECT_NE(res.body.find("href=\"lab.css\""), std::string::npos);
    }
    const std::string csp = sfx_lab::page_csp();
    EXPECT_NE(csp.find("script-src 'self';"), std::string::npos);
    EXPECT_NE(csp.find("style-src 'self';"), std::string::npos);
    EXPECT_NE(csp.find("frame-ancestors 'none'"), std::string::npos);
}

TEST(SfxLab, ServesTheScriptsAndStyleSheet) {
    sfx_lab::SfxLabPlugin plugin;
    const auto dsp = get(plugin, "/dsp.js");
    EXPECT_EQ(dsp.status, 200);
    EXPECT_EQ(dsp.headers.at("content-type"), "text/javascript; charset=utf-8");
    EXPECT_NE(dsp.body.find("const PS = { SOUNDS, ENVS, BANDS, MAT, defaults, convolveStereo"), std::string::npos);
    const auto app = get(plugin, "/app.js");
    EXPECT_EQ(app.status, 200);
    EXPECT_EQ(app.headers.at("content-type"), "text/javascript; charset=utf-8");
    const auto css = get(plugin, "/lab.css");
    EXPECT_EQ(css.status, 200);
    EXPECT_EQ(css.headers.at("content-type"), "text/css; charset=utf-8");
    for (const auto* res : {&dsp, &app, &css}) EXPECT_EQ(res->headers.at("x-content-type-options"), "nosniff");
}

TEST(SfxLab, ThePageNeedsNothingTheCspRefuses) {
    sfx_lab::SfxLabPlugin plugin;
    const std::regex inline_script(R"(<script(?![^>]*\ssrc=)[^>]*>)");
    const std::string html = get(plugin, "/").body;
    EXPECT_FALSE(std::regex_search(html, inline_script));
    EXPECT_EQ(html.find("<style"), std::string::npos);
    for (const char* sub : {"/", "/app.js", "/dsp.js", "/lab.css"}) {
        const std::string body = get(plugin, sub).body;
        EXPECT_EQ(body.find("http://"), std::string::npos);
        EXPECT_EQ(body.find("https://"), std::string::npos);
        if (std::string(sub) != "/lab.css") EXPECT_EQ(body.find(" style=\""), std::string::npos);
    }
}

TEST(SfxLab, RefusesWritesAndUnknownPaths) {
    sfx_lab::SfxLabPlugin plugin;
    EXPECT_EQ(plugin.handle(request("POST", "/sfx_lab/"), "/").status, 405);
    EXPECT_EQ(plugin.handle(request("PUT", "/sfx_lab/dsp.js"), "/dsp.js").status, 405);
    EXPECT_EQ(get(plugin, "/render.js").status, 404);
    EXPECT_EQ(get(plugin, "/../web/").status, 404);
    EXPECT_EQ(get(plugin, "/api/state").status, 404);
}

TEST(SfxLab, HealthReportsTheLab) {
    sfx_lab::SfxLabPlugin plugin;
    const auto res = get(plugin, "/api/health");
    EXPECT_EQ(res.status, 200);
    EXPECT_NE(res.body.find("\"ok\":true"), std::string::npos);
    EXPECT_NE(res.body.find("\"sounds\":9"), std::string::npos);
}
