#pragma once
/// "sfx_lab" plugin: the physics-model sound effect lab (spec/feature/tool/sfx_lab.md).
/// One page, compiled into the executable, that synthesizes nine sound effects
/// from physics and plays them dry or through four rooms' reverberation, all
/// in the browser (Web Audio). The plugin only serves files; it has no state
/// and no mutation.
///   GET /            the page (also /index.html)
///   GET /dsp.js      the synthesis code (also runs under Node)
///   GET /app.js, /lab.css
///   GET /api/health
#include "../common/json_util.h"

#include "ergo/studio/host/plugin.h"

#include <memory>
#include <string>

namespace ergo::studio::plugins::sfx_lab {

/// Content-Security-Policy of the page: own origin only, no frames, no
/// network beyond it (the page asks the server for nothing but its files).
std::string page_csp();

class SfxLabPlugin final : public host::IPlugin, public host::IPluginHttp, public host::IPluginHealth {
public:
    SfxLabPlugin();

    const host::PluginInfo& info() const override { return info_; }
    host::IPluginHttp*      http() override { return this; }
    host::IPluginHealth*    health() override { return this; }

    net::HttpResponse handle(const net::HttpRequest& req, const std::string& sub_path) override;
    JsonValue         snapshot() const override;

private:
    host::PluginInfo info_;
};

std::unique_ptr<host::IPlugin> make_sfx_lab_plugin(const host::LogFn& log);

} // namespace ergo::studio::plugins::sfx_lab
