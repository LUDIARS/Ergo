#pragma once
/// The launcher's HTTP API, in front of the next handler:
///   GET  /api/launcher/projects       {open: {source, name, root, style, domain, plugins} | null, projects: [row], notice}
///   GET  /api/launcher/domains        {domains: [{id, title, extends, plugins, source}], errors: [text]}
///   GET  /api/launcher/intake         {name, root, style, domain, items: [intake_json], plugins: [{id, source}], errors}
///   POST /api/launcher/intake/preview {ids?}   {files: [{path, text}], errors}   (nothing written)
///   POST /api/launcher/intake/create  {ids?}   {ok, written: [path], errors}     loopback only; never replaces a file
/// The intake (intake.h) answers 409 when no project is open; "plugins" there are the plan's
/// missing plugins with the profile's install source ("" = none given).
/// "plugins" of the open project is its plugin plan (domain.h plan_json) when the routes have
/// the project's plugin set.
///   POST /api/launcher/open           {source}
///   POST /api/launcher/close          {}
///   POST /api/launcher/add            {source}   loopback only
///   POST /api/launcher/remove         {source}   loopback only
/// Adding and removing change the list on this machine, so a request that came
/// in on the remote gate (net::Gate::remote) is refused, like the other
/// loopback-only operations (ingress/remote_scope.h). The entrance check has
/// already run.
#include "ergo/studio/net/server.h"
#include "ergo/studio/project/launcher.h"
#include "ergo/studio/project/project_plugins.h"

#include <string>

namespace ergo::studio::project {

class LauncherRoutes final : public net::IHttpHandler {
public:
    /// `plugins` may be null (no plan in the answers, /domains answers 404).
    LauncherRoutes(Launcher& launcher, net::IHttpHandler& next, const ProjectPlugins* plugins = nullptr);

    net::HttpResponse handle(const net::HttpRequest& req) override;

private:
    net::HttpResponse list() const;
    net::HttpResponse domains() const;
    net::HttpResponse intake(const std::string& what, const net::HttpRequest& req) const;
    net::HttpResponse act(const std::string& what, const net::HttpRequest& req);

    Launcher&          launcher_;
    net::IHttpHandler& next_;
    const ProjectPlugins* plugins_;
};

} // namespace ergo::studio::project
