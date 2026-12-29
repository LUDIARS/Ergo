#include "bgm_lab_plugin.h"

#include "../common/file_io.h"
#include "../common/mutation_guard.h"

#include <fstream>
#include <iterator>
#include <optional>
#include <utility>

// The page, compiled in by ergo_embed_text (CMakeLists.txt).
extern const char        ergo_bgm_lab_index_html[];
extern const std::size_t ergo_bgm_lab_index_html_size;
extern const char        ergo_bgm_lab_bgm_css[];
extern const std::size_t ergo_bgm_lab_bgm_css_size;
extern const char        ergo_bgm_lab_app_js[];
extern const std::size_t ergo_bgm_lab_app_js_size;
extern const char        ergo_bgm_lab_engine_js[];
extern const std::size_t ergo_bgm_lab_engine_js_size;

namespace ergo::studio::plugins::bgm_lab {

namespace {

constexpr std::size_t kMaxSongs = 8u << 20;  // songs.json
constexpr std::size_t kMaxTones = 64u << 10;

net::HttpResponse body_of(std::string body, const char* type) {
    net::HttpResponse res;
    res.status = 200;
    res.body = std::move(body);
    res.headers["content-type"] = type;
    res.headers["x-content-type-options"] = "nosniff";
    res.headers["cache-control"] = "no-cache";
    res.headers["referrer-policy"] = "no-referrer";
    return res;
}

net::HttpResponse refuse(int status, const char* error, const std::string& message) {
    return json_response(status, jobj({{"error", jstr(error)}, {"message", jstr(message)}}));
}

/// The whole file, or nullopt when it is not there or larger than `most`.
std::optional<std::string> read_up_to(const std::filesystem::path& p, std::size_t most) {
    std::ifstream in(p, std::ios::binary);
    if (!in) return std::nullopt;
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (text.size() > most) return std::nullopt;
    return text;
}

/// Voicings: { "<part>": { "<number>": n | [n, ...], ... }, ... } and nothing else.
bool is_tones(const JsonValue& v) {
    if (!v.is_object() || !v.o) return false;
    for (const auto& [part, tone] : *v.o) {
        if (part.empty() || !tone.is_object() || !tone.o) return false;
        for (const auto& [name, value] : *tone.o) {
            if (value.is_number()) continue;
            if (!value.is_array() || !value.a || value.a->size() > 8u) return false;
            for (const auto& n : *value.a) {
                if (!n.is_number()) return false;
            }
        }
    }
    return true;
}

} // namespace

std::string page_csp() {
    return "default-src 'self'; img-src 'self' data:; connect-src 'self'; style-src 'self'; "
           "script-src 'self' 'wasm-unsafe-eval'; frame-src 'none'; frame-ancestors 'none'; base-uri 'none'; "
           "form-action 'none'";
}

BgmLabPlugin::BgmLabPlugin(std::filesystem::path dir, host::LogFn log)
    : info_{"bgm_lab", "BGM 調整室",
            "Sonus の楽譜データの BGM を鳴らし、パートの出し入れ・曲から曲への移り・音色 (波形・ゆらぎ・強さ・余韻) を調整する。",
            "\xF0\x9F\x8E\xBC", "browser: http://{addr}/bgm_lab/"},
      dir_(std::move(dir)), log_(std::move(log)) {}

net::HttpResponse BgmLabPlugin::handle(const net::HttpRequest& req, const std::string& sub) {
    if (sub == "/api/tones") {
        if (req.method != "POST") return refuse(405, "method_not_allowed", "POST だけです");
        return save(req);
    }
    if (req.method != "GET") return refuse(405, "method_not_allowed", "GET だけです");
    if (sub == "/" || sub == "/index.html") {
        auto res = body_of({ergo_bgm_lab_index_html, ergo_bgm_lab_index_html_size}, "text/html; charset=utf-8");
        res.headers["content-security-policy"] = page_csp();
        res.headers["x-frame-options"] = "DENY";
        return res;
    }
    if (sub == "/bgm.css") return body_of({ergo_bgm_lab_bgm_css, ergo_bgm_lab_bgm_css_size}, "text/css; charset=utf-8");
    if (sub == "/app.js") return body_of({ergo_bgm_lab_app_js, ergo_bgm_lab_app_js_size}, "text/javascript; charset=utf-8");
    if (sub == "/engine.js") return body_of({ergo_bgm_lab_engine_js, ergo_bgm_lab_engine_js_size}, "text/javascript; charset=utf-8");
    if (sub == "/songs.json") return songs();
    if (sub == "/api/health") return json_response(200, snapshot());
    return refuse(404, "not_found", "ありません");
}

net::HttpResponse BgmLabPlugin::songs() const {
    if (dir_.empty()) return refuse(404, "not_configured", "ERGO_BGM_DIR に曲のフォルダを指定してください");
    const std::lock_guard<std::mutex> lock(files_);
    auto text = read_up_to(dir_ / "songs.json", kMaxSongs);
    if (!text) return refuse(404, "no_songs", "songs.json がありません");
    const auto open = text->find_first_not_of(" \t\r\n");
    if (open == std::string::npos || (*text)[open] != '{') return refuse(500, "bad_songs", "songs.json を読めません");
    std::string saved = "{}";
    if (auto tones = read_up_to(dir_ / "tones.json", kMaxTones)) {
        JsonValue v;
        if (ergo::common::jsonm::parse(*tones, v) && is_tones(v)) saved = to_json(v);
        else if (log_) log_("warn", "[bgm_lab] tones.json is not a set of voicings; ignored");
    }
    text->insert(open + 1, "\"can_save\":true,\"saved\":" + saved + ",");
    return body_of(std::move(*text), "application/json; charset=utf-8");
}

net::HttpResponse BgmLabPlugin::save(const net::HttpRequest& req) {
    if (const auto why = check_mutation(req.method, req.header("host"), req.header("origin"), req.header("content-type"))) {
        if (log_) log_("warn", "[bgm_lab] refused: " + *why);
        return refuse(403, "forbidden", *why);
    }
    if (dir_.empty()) return refuse(503, "not_configured", "ERGO_BGM_DIR に曲のフォルダを指定してください");
    JsonValue v;
    if (req.body.size() > kMaxTones || !ergo::common::jsonm::parse(req.body, v) || !is_tones(v)) {
        return refuse(400, "invalid_request", "音色の調整値ではありません");
    }
    const std::lock_guard<std::mutex> lock(files_);
    std::string err;
    if (!write_text_file(dir_ / "tones.json", to_json(v), err)) {
        if (log_) log_("error", "[bgm_lab] cannot save tones.json: " + err);
        return refuse(500, "not_saved", "保存できませんでした");
    }
    if (log_) log_("info", "[bgm_lab] saved tones.json");
    return json_response(200, jobj({{"ok", jbool(true)}}));
}

JsonValue BgmLabPlugin::snapshot() const {
    std::error_code ec;
    return jobj({{"ok", jbool(true)}, {"configured", jbool(!dir_.empty())},
                 {"songs", jbool(!dir_.empty() && std::filesystem::is_regular_file(dir_ / "songs.json", ec))}});
}

std::unique_ptr<host::IPlugin> make_bgm_lab_plugin(const std::filesystem::path& dir, const host::LogFn& log) {
    return std::make_unique<BgmLabPlugin>(dir, log);
}

} // namespace ergo::studio::plugins::bgm_lab
