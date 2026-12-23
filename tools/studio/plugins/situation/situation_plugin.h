#pragma once
/// "situation" plugin (spec/feature/tool/situation.md): edits a game's situation set on disk and
/// talks to the running game (ergo_situation_link) over /situation/ws.
///
/// Files: the three folders of the open project's profile ("situation": {dir, scenes, assets}).
///   GET  /api/health
///   GET  /api/set                 layers, keys, facts, one row per definition
///   GET  /api/situation?id=       {definition, findings, stages, needs}
///   POST /api/situation           {definition, create?}   check, then save (422 + findings when refused)
///   POST /api/situation/delete    {id}
///   GET  /api/check               {usable, findings}
///   GET  /api/stages              {stages: [{id, situation, title, recipe}]}
///   POST /api/stage               {recipe}                check, then save
///   POST /api/stage/delete        {id}
///   GET  /api/lock                {entries}
///   POST /api/lock/assign         {asset, kind?, file | name}
///   GET  /api/files?kind=scenes|assets&q=    {files, truncated}  (at most 500)
///   POST /api/export              writes <dir>/out/situation.pack.json
/// The running game (a try never writes a file; saving is the routes above):
///   GET  /api/live                {games: [{app, caps, set_hash, state, reports}], requires}
///   POST /api/live/{pin,unpin,preview,preview_clear,fact,stage,stage_clear,capture,reload}
///                                 relayed to one game, answered with its `ack` (2 s limit)
/// Every POST passes mutation_guard and is refused on the remote gate.
#include "live_games.h"
#include "situation_store.h"

#include "../common/client_set.h"
#include "../common/profile_source.h"

#include "ergo/studio/host/plugin.h"

#include <chrono>
#include <memory>
#include <mutex>
#include <optional>

namespace ergo::studio::plugins::situation {

class SituationPlugin final : public host::IPlugin, public host::IPluginHttp, public host::IPluginSocket,
                              public host::IPluginHealth {
public:
    /// How long a relayed request waits for the game's `ack`.
    static constexpr std::chrono::milliseconds kAckTimeout{2000};
    /// Largest frame taken from a game; bigger ones are dropped.
    static constexpr std::size_t kMaxFrameBytes = 4 * 1024 * 1024;
    /// Most files `GET files` lists.
    static constexpr std::size_t kMaxListedFiles = 500;

    /// `ack_timeout` is shortened by tests.
    SituationPlugin(std::shared_ptr<const IProfileSource> profiles, host::LogFn log,
                    std::chrono::milliseconds ack_timeout = kAckTimeout);

    /// The plugin's id ("situation"), title and description.
    const host::PluginInfo& info() const override { return info_; }
    /// The routes under /situation/api/.
    host::IPluginHttp* http() override { return this; }
    /// The games' entrance, /situation/ws.
    host::IPluginSocket* socket() override { return this; }
    /// What `GET /api/health` answers.
    host::IPluginHealth* health() override { return this; }

    /// One request under /situation (`sub_path` starts at "/api/...").
    net::HttpResponse handle(const net::HttpRequest& req, const std::string& sub_path) override;
    /// A game connected: its frames go to the live state, its close forgets it.
    net::WsHandlers on_open(const net::HttpRequest& req, std::shared_ptr<net::IWsConnection> conn) override;
    /// {ok, configured, games}.
    JsonValue snapshot() const override;

    /// Grows when `GET live` would answer differently (the tab redraws on it).
    uint64_t live_revision() const { return live_.revision(); }

private:
    /// What a relayed operation needs: the `hello` capability, and whether a recipe comes back.
    struct LiveOp {
        const char* name;
        const char* cap;
        bool        wants_recipe;
    };
    static const LiveOp* find_op(const std::string& name);

    SituationRoots    roots() const;
    net::HttpResponse read_route(const net::HttpRequest& req, const std::string& path, const SituationStore& store);
    net::HttpResponse write_route(const std::string& path, const JsonValue& body, SituationStore& store);
    net::HttpResponse list_files(const net::HttpRequest& req, const SituationRoots& roots) const;
    /// nullopt = the write may go on; otherwise the refusal (method, gate, mutation_guard, body).
    std::optional<net::HttpResponse> refuse_write(const net::HttpRequest& req, const std::string& path,
                                                  std::optional<JsonValue>& body);

    // situation_live_routes.cpp
    net::HttpResponse live_snapshot() const;
    net::HttpResponse live_route(const std::string& op, const JsonValue& body);
    /// The frame to send for `op` ({type, ...} without seq), or nullopt with `err`.
    std::optional<JsonValue> live_frame(const std::string& op, const JsonValue& body, std::string& err) const;
    net::HttpResponse relay(const GameInfo& game, const LiveOp& op, JsonValue frame);

    host::PluginInfo                      info_;
    std::shared_ptr<const IProfileSource> profiles_;
    host::LogFn                           log_;
    std::chrono::milliseconds             ack_timeout_;
    ClientSet                             clients_;
    LiveGames                             live_;
    std::mutex                            write_mtx_;   ///< one write to the folder at a time
};

/// The built-in factory: the plugin over the open project's profile.
std::unique_ptr<host::IPlugin> make_situation_plugin(std::shared_ptr<const IProfileSource> profiles,
                                                     const host::LogFn& log);

} // namespace ergo::studio::plugins::situation
