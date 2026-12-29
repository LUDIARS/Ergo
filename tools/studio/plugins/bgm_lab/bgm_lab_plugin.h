#pragma once
/// "bgm_lab" plugin: listen to and voice a game's score music (spec/feature/tool/bgm_lab.md).
/// One page, compiled into the executable, that plays the scores of a project with the Sonus score
/// player (WebAssembly) in the browser: parts in and out, song to song without a gap, and the
/// voicing (snd_score_tone) of every part.
///   GET  /                the page (also /index.html), /bgm.css, /app.js, /engine.js
///   GET  /songs.json      ERGO_BGM_DIR/songs.json with the saved voicings put in
///   POST /api/tones       saves the voicings to ERGO_BGM_DIR/tones.json (this machine only)
///   GET  /api/health
#include "../common/json_util.h"

#include "ergo/studio/host/plugin.h"

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>

namespace ergo::studio::plugins::bgm_lab {

/// Content-Security-Policy of the page: own origin only, and WebAssembly for the player.
std::string page_csp();

class BgmLabPlugin final : public host::IPlugin, public host::IPluginHttp, public host::IPluginHealth {
public:
    BgmLabPlugin(std::filesystem::path dir, host::LogFn log);

    const host::PluginInfo& info() const override { return info_; }
    host::IPluginHttp*      http() override { return this; }
    host::IPluginHealth*    health() override { return this; }

    net::HttpResponse handle(const net::HttpRequest& req, const std::string& sub_path) override;
    JsonValue         snapshot() const override;

private:
    net::HttpResponse songs() const;
    net::HttpResponse save(const net::HttpRequest& req);

    host::PluginInfo      info_;
    std::filesystem::path dir_;  ///< ERGO_BGM_DIR; empty = not set
    host::LogFn           log_;
    mutable std::mutex    files_;
};

std::unique_ptr<host::IPlugin> make_bgm_lab_plugin(const std::filesystem::path& dir, const host::LogFn& log);

} // namespace ergo::studio::plugins::bgm_lab
