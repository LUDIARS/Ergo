#include "ergo/studio/project/launcher_routes.h"

#include "ergo/common/json_min.h"
#include "ergo/studio/project/intake.h"

#include <utility>

namespace ergo::studio::project {

namespace jsonm = ergo::common::jsonm;

namespace {

constexpr const char* kPrefix = "/api/launcher/";

jsonm::JsonValue str(const std::string& s) { return jsonm::JsonValue::make_string(s); }

net::HttpResponse fail(int status, const std::string& err) {
    jsonm::JsonValue out = jsonm::JsonValue::make_object();
    out.set("ok", jsonm::JsonValue::make_bool(false));
    out.set("err", str(err));
    return net::HttpResponse::json(status, jsonm::serialize(out));
}

net::HttpResponse ok() { return net::HttpResponse::json(200, "{\"ok\":true}"); }

} // namespace

LauncherRoutes::LauncherRoutes(Launcher& launcher, net::IHttpHandler& next, const ProjectPlugins* plugins)
    : launcher_(launcher), next_(next), plugins_(plugins) {}

net::HttpResponse LauncherRoutes::handle(const net::HttpRequest& req) {
    if (req.path.rfind(kPrefix, 0) != 0) return next_.handle(req);
    const std::string what = req.path.substr(std::char_traits<char>::length(kPrefix));
    if (what == "projects") {
        if (req.method != "GET") return fail(405, "method not allowed");
        return list();
    }
    if (what == "domains") {
        if (req.method != "GET") return fail(405, "method not allowed");
        if (plugins_ == nullptr) return fail(404, "not found");
        return domains();
    }
    if (what == "intake" || what == "intake/preview" || what == "intake/create") {
        if (plugins_ == nullptr) return fail(404, "not found");
        if (what == "intake" && req.method != "GET") return fail(405, "method not allowed");
        if (what != "intake" && req.method != "POST") return fail(405, "method not allowed");
        return intake(what, req);
    }
    if (what != "open" && what != "close" && what != "add" && what != "remove") return fail(404, "not found");
    if (req.method != "POST") return fail(405, "method not allowed");
    return act(what, req);
}

net::HttpResponse LauncherRoutes::list() const {
    jsonm::JsonValue rows = jsonm::JsonValue::make_array();
    for (const LauncherRow& r : launcher_.rows()) {
        jsonm::JsonValue item = jsonm::JsonValue::make_object();
        item.set("source", str(r.source));
        item.set("name", str(r.name));
        item.set("root", str(r.root));
        item.set("style", str(r.style));
        item.set("domain", str(r.domain));
        item.set("last_opened", str(r.last_opened));
        item.set("recent", jsonm::JsonValue::make_bool(r.recent));
        item.set("missing", jsonm::JsonValue::make_bool(r.missing));
        item.set("open", jsonm::JsonValue::make_bool(r.open));
        rows.push(std::move(item));
    }
    jsonm::JsonValue out = jsonm::JsonValue::make_object();
    const auto current = launcher_.project().current();
    if (current) {
        jsonm::JsonValue open = jsonm::JsonValue::make_object();
        open.set("source", str(current->source));
        open.set("name", str(current->name));
        open.set("root", str(current->root));
        open.set("style", str(current->style));
        open.set("domain", str(current->domain));
        if (plugins_ != nullptr) open.set("plugins", plan_json(plugins_->plan()));
        out.set("open", std::move(open));
    } else {
        out.set("open", jsonm::JsonValue::make_null());
    }
    out.set("projects", std::move(rows));
    out.set("notice", str(launcher_.notice()));
    return net::HttpResponse::json(200, jsonm::serialize(out));
}

net::HttpResponse LauncherRoutes::domains() const {
    const DomainSet set = plugins_->domains();
    jsonm::JsonValue list = jsonm::JsonValue::make_array();
    for (const DomainDefinition& d : set.domains) {
        jsonm::JsonValue item = jsonm::JsonValue::make_object();
        item.set("id", str(d.id));
        item.set("title", str(d.title));
        jsonm::JsonValue extends = jsonm::JsonValue::make_array();
        for (const auto& e : d.extends) extends.push(str(e));
        item.set("extends", std::move(extends));
        jsonm::JsonValue ids = jsonm::JsonValue::make_array();
        for (const auto& p : d.plugins) ids.push(str(p));
        item.set("plugins", std::move(ids));
        item.set("source", str(d.source.u8string()));
        list.push(std::move(item));
    }
    jsonm::JsonValue errors = jsonm::JsonValue::make_array();
    for (const auto& e : set.errors) errors.push(str(e));
    jsonm::JsonValue out = jsonm::JsonValue::make_object();
    out.set("domains", std::move(list));
    out.set("errors", std::move(errors));
    return net::HttpResponse::json(200, jsonm::serialize(out));
}

namespace {

std::vector<std::string> ids_of(const jsonm::JsonValue& body, bool& ok) {
    std::vector<std::string> ids;
    ok = true;
    const jsonm::JsonValue* list = body.find("ids");
    if (list == nullptr) return ids;
    if (!list->is_array()) {
        ok = false;
        return ids;
    }
    for (const auto& v : *list->a) {
        if (!v.is_string()) {
            ok = false;
            return {};
        }
        ids.push_back(v.s);
    }
    return ids;
}

jsonm::JsonValue strings(const std::vector<std::string>& v) {
    jsonm::JsonValue a = jsonm::JsonValue::make_array();
    for (const auto& s : v) a.push(str(s));
    return a;
}

} // namespace

net::HttpResponse LauncherRoutes::intake(const std::string& what, const net::HttpRequest& req) const {
    if (what == "intake/create" && req.gate != net::Gate::local) {
        return fail(403, "files can only be written into the project from this machine");
    }
    const auto current = launcher_.project().current();
    if (!current) return fail(409, "no project is open");
    std::vector<std::string> errors;
    const auto checks = intake_checks(plugins_->domains(), current->domain, errors);
    const DiskProbe probe(std::filesystem::u8path(current->root));
    const IntakeProject project{current->name, current->style};
    const auto items = inspect_intake(checks, probe, project);

    if (what == "intake") {
        jsonm::JsonValue missing = jsonm::JsonValue::make_array();
        for (const auto& id : plugins_->plan().missing) {
            jsonm::JsonValue m = jsonm::JsonValue::make_object();
            m.set("id", str(id));
            const auto source = current->plugin_sources.find(id);
            m.set("source", str(source == current->plugin_sources.end() ? std::string() : source->second));
            missing.push(std::move(m));
        }
        jsonm::JsonValue out = jsonm::JsonValue::make_object();
        out.set("name", str(current->name));
        out.set("root", str(current->root));
        out.set("style", str(current->style));
        out.set("domain", str(current->domain));
        out.set("items", intake_json(items));
        out.set("plugins", std::move(missing));
        out.set("errors", strings(errors));
        return net::HttpResponse::json(200, jsonm::serialize(out));
    }

    jsonm::JsonValue body;
    if (!jsonm::parse(req.body.empty() ? std::string("{}") : req.body, body) || !body.is_object())
        return fail(400, "body must be a JSON object");
    bool ids_ok = true;
    const auto ids = ids_of(body, ids_ok);
    if (!ids_ok) return fail(400, "ids must be an array of check ids");
    const auto files = intake_files(items, ids, probe, project, errors);
    jsonm::JsonValue out = jsonm::JsonValue::make_object();
    if (what == "intake/preview") {
        jsonm::JsonValue list = jsonm::JsonValue::make_array();
        for (const auto& f : files) {
            jsonm::JsonValue o = jsonm::JsonValue::make_object();
            o.set("path", str(f.path));
            o.set("text", str(f.text));
            list.push(std::move(o));
        }
        out.set("files", std::move(list));
    } else {
        const auto written = write_intake_files(std::filesystem::u8path(current->root), files, errors);
        out.set("ok", jsonm::JsonValue::make_bool(true));
        out.set("written", strings(written));
    }
    out.set("errors", strings(errors));
    return net::HttpResponse::json(200, jsonm::serialize(out));
}

net::HttpResponse LauncherRoutes::act(const std::string& what, const net::HttpRequest& req) {
    if ((what == "add" || what == "remove") && req.gate != net::Gate::local) {
        return fail(403, "the project list can only be changed from this machine");
    }
    if (what == "close") {
        launcher_.close();
        return ok();
    }
    jsonm::JsonValue body;
    if (!jsonm::parse(req.body, body) || !body.is_object()) return fail(400, "body must be a JSON object");
    const jsonm::JsonValue* source = body.find("source");
    if (source == nullptr || !source->is_string() || source->s.empty()) return fail(400, "source is required");
    std::string err;
    bool done = false;
    if (what == "open") done = launcher_.open(source->s, err);
    else if (what == "add") done = launcher_.add(source->s, err);
    else done = launcher_.remove(source->s, err);
    return done ? ok() : fail(what == "remove" ? 404 : 409, err);
}

} // namespace ergo::studio::project
