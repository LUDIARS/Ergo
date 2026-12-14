#pragma once
/// Routes the Studio server's requests to the loaded plugins:
///   GET /api/health, GET /api/plugins     -> health_report / plugin_list
///   /<id>, /<id>/...                      -> plugin[id].http()  (prefix stripped)
///   WS /<id>/ws                           -> plugin[id].socket()
/// Owns the plugins for the lifetime of the server. With a selection
/// (plugin_selection.h), a plugin outside it answers 404, takes no socket and is
/// left out of /api/health and /api/plugins.
#include "ergo/studio/host/plugin_loader.h"
#include "ergo/studio/host/plugin_selection.h"
#include "ergo/studio/net/server.h"

#include <map>
#include <memory>
#include <vector>

namespace ergo::studio::host {

class PluginHost final : public net::IHttpHandler, public net::IWsAcceptor {
public:
    PluginHost(LoadResult loaded, LogFn log);

    net::HttpResponse handle(const net::HttpRequest& req) override;
    bool              accepts(const std::string& plugin_id) const override;
    net::WsHandlers   accept(const std::string& plugin_id, const net::HttpRequest& req,
                             std::shared_ptr<net::IWsConnection> conn) override;

    /// Mounted plugins in load order (the shell builds its tabs from these).
    const std::vector<IPlugin*>&        plugins() const { return order_; }
    const std::vector<RejectedPlugin>&  rejected() const { return rejected_; }

    /// Null = every plugin is in use. Set once, before the server starts.
    void set_selection(std::shared_ptr<const IPluginSelection> selection) { selection_ = std::move(selection); }
    bool active(const std::string& plugin_id) const;
    bool active(const IPlugin& p) const;
    /// The plugins in use now, in load order.
    std::vector<IPlugin*> active_plugins() const;
    /// The selection's revision (0 without one).
    uint64_t selection_revision() const { return selection_ ? selection_->revision() : 0; }

private:
    std::vector<LoadedPlugin>        owned_;
    std::vector<IPlugin*>            order_;
    std::map<std::string, IPlugin*>  by_id_;
    std::vector<RejectedPlugin>      rejected_;
    LogFn                            log_;
    std::shared_ptr<const IPluginSelection> selection_;
};

} // namespace ergo::studio::host
