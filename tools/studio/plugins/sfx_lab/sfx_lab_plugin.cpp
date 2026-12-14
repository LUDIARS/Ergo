#include "sfx_lab_plugin.h"

#include "../common/json_util.h"

// The page, compiled in by ergo_embed_text (CMakeLists.txt).
extern const char        ergo_sfx_lab_index_html[];
extern const std::size_t ergo_sfx_lab_index_html_size;
extern const char        ergo_sfx_lab_dsp_js[];
extern const std::size_t ergo_sfx_lab_dsp_js_size;
extern const char        ergo_sfx_lab_app_js[];
extern const std::size_t ergo_sfx_lab_app_js_size;
extern const char        ergo_sfx_lab_lab_css[];
extern const std::size_t ergo_sfx_lab_lab_css_size;

namespace ergo::studio::plugins::sfx_lab {

namespace {

net::HttpResponse page_file(const char* body, std::size_t size, const char* type) {
    net::HttpResponse res;
    res.status = 200;
    res.body.assign(body, size);
    res.headers["content-type"] = type;
    res.headers["x-content-type-options"] = "nosniff";
    res.headers["cache-control"] = "no-cache";
    res.headers["referrer-policy"] = "no-referrer";
    return res;
}

} // namespace

std::string page_csp() {
    return "default-src 'self'; img-src 'self' data:; media-src 'self' blob:; connect-src 'self'; "
           "style-src 'self'; script-src 'self'; frame-src 'none'; frame-ancestors 'none'; base-uri 'none'; "
           "form-action 'none'";
}

SfxLabPlugin::SfxLabPlugin()
    : info_{"sfx_lab", "効果音ラボ",
            "物理モデルのプロシージャル効果音 (木・鉄板・グラス・ボール・鉄球・きしみ・水滴・雨・風) を、"
            "書斎・ホール・トンネル・谷の反響つきでブラウザで合成して聴き比べる。",
            "\xF0\x9F\x94\x8A", "browser: http://{addr}/sfx_lab/"} {}

net::HttpResponse SfxLabPlugin::handle(const net::HttpRequest& req, const std::string& sub) {
    if (req.method != "GET") return net::HttpResponse::json(405, "{\"ok\":false,\"err\":\"method not allowed\"}");
    if (sub == "/" || sub == "/index.html") {
        auto res = page_file(ergo_sfx_lab_index_html, ergo_sfx_lab_index_html_size, "text/html; charset=utf-8");
        res.headers["content-security-policy"] = page_csp();
        res.headers["x-frame-options"] = "DENY";
        return res;
    }
    if (sub == "/dsp.js") return page_file(ergo_sfx_lab_dsp_js, ergo_sfx_lab_dsp_js_size, "text/javascript; charset=utf-8");
    if (sub == "/app.js") return page_file(ergo_sfx_lab_app_js, ergo_sfx_lab_app_js_size, "text/javascript; charset=utf-8");
    if (sub == "/lab.css") return page_file(ergo_sfx_lab_lab_css, ergo_sfx_lab_lab_css_size, "text/css; charset=utf-8");
    if (sub == "/api/health") return json_response(200, snapshot());
    return net::HttpResponse::json(404, "{\"ok\":false,\"err\":\"not found\"}");
}

JsonValue SfxLabPlugin::snapshot() const {
    return jobj({{"ok", jbool(true)}, {"sounds", jnum(9)}, {"environments", jnum(4)}});
}

std::unique_ptr<host::IPlugin> make_sfx_lab_plugin(const host::LogFn&) {
    return std::make_unique<SfxLabPlugin>();
}

} // namespace ergo::studio::plugins::sfx_lab
