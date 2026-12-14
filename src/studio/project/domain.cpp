#include "ergo/studio/project/domain.h"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace ergo::studio::project {

namespace fs    = std::filesystem;
namespace jsonm = ergo::common::jsonm;

namespace {

bool id_char(char c, bool allow_slash) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || (allow_slash && c == '/');
}

bool valid_id(const std::string& id, bool allow_slash) {
    if (id.empty() || id.size() > 64) return false;
    return std::all_of(id.begin(), id.end(), [&](char c) { return id_char(c, allow_slash); });
}

bool read_ids(const jsonm::JsonValue& obj, const char* key, bool allow_slash, std::vector<std::string>& out,
              std::string& err) {
    const jsonm::JsonValue* list = obj.find(key);
    if (list == nullptr) return true;
    if (!list->is_array()) {
        err = std::string("\"") + key + "\" must be an array of ids";
        return false;
    }
    for (const auto& item : *list->a) {
        if (!item.is_string() || !valid_id(item.s, allow_slash)) {
            err = std::string("\"") + key + "\" holds an invalid id";
            return false;
        }
        if (std::find(out.begin(), out.end(), item.s) == out.end()) out.push_back(item.s);
    }
    return true;
}

void push_unique(std::vector<std::string>& v, const std::string& s) {
    if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
}

std::optional<std::string> read_file(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

bool ends_with(const std::string& s, const std::string& suffix) {
    return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

} // namespace

const DomainDefinition* DomainSet::find(const std::string& id) const {
    for (const auto& d : domains)
        if (d.id == id) return &d;
    return nullptr;
}

std::optional<DomainDefinition> parse_domain(const std::string& text, const fs::path& file, std::string& err) {
    jsonm::JsonValue json;
    if (!jsonm::parse(text, json) || !json.is_object()) {
        err = "not a JSON object";
        return std::nullopt;
    }
    DomainDefinition d;
    d.source = file;
    const jsonm::JsonValue* id = json.find("id");
    if (id == nullptr || !id->is_string() || !valid_id(id->s, false)) {
        err = "\"id\" must be a lowercase id ([a-z0-9_-])";
        return std::nullopt;
    }
    d.id = id->s;
    if (const jsonm::JsonValue* title = json.find("title"); title != nullptr) {
        if (!title->is_string()) {
            err = "\"title\" must be a string";
            return std::nullopt;
        }
        d.title = title->s;
    }
    if (d.title.empty()) d.title = d.id;
    if (!read_ids(json, "extends", false, d.extends, err)) return std::nullopt;
    if (!read_ids(json, "plugins", true, d.plugins, err)) return std::nullopt;
    if (std::find(d.extends.begin(), d.extends.end(), d.id) != d.extends.end()) {
        err = "a domain cannot extend itself";
        return std::nullopt;
    }
    if (const jsonm::JsonValue* intake = json.find("intake"); intake != nullptr) {
        if (!intake->is_array()) {
            err = "\"intake\" must be an array";
            return std::nullopt;
        }
        d.intake = *intake;
    }
    return d;
}

DomainSet load_domains(const std::vector<DomainFolder>& folders) {
    DomainSet out;
    for (const auto& folder : folders) {
        std::error_code ec;
        if (folder.dir.empty() || !fs::is_directory(folder.dir, ec)) continue;
        std::vector<fs::path> files;
        for (const auto& entry : fs::directory_iterator(folder.dir, ec)) {
            if (!entry.is_regular_file(ec)) continue;
            if (ends_with(entry.path().filename().u8string(), folder.suffix)) files.push_back(entry.path());
        }
        std::sort(files.begin(), files.end());
        std::set<std::string> seen_here;
        for (const auto& file : files) {
            const auto text = read_file(file);
            std::string err;
            auto d = text ? parse_domain(*text, file, err) : std::nullopt;
            if (!text) err = "cannot be read";
            if (!d) {
                out.errors.push_back(file.u8string() + ": " + err);
                continue;
            }
            if (!seen_here.insert(d->id).second) {
                out.errors.push_back(file.u8string() + ": domain \"" + d->id + "\" is already defined in this folder");
                continue;
            }
            auto same = std::find_if(out.domains.begin(), out.domains.end(),
                                     [&](const DomainDefinition& x) { return x.id == d->id; });
            if (same != out.domains.end()) *same = std::move(*d);   // a later folder wins
            else out.domains.push_back(std::move(*d));
        }
    }
    return out;
}

std::vector<DomainFolder> studio_domain_folders(const fs::path& exe_dir, const fs::path& home,
                                                const std::string& plugin_dirs) {
    std::vector<DomainFolder> out;
    if (!exe_dir.empty()) out.push_back({exe_dir / "domains", ".json"});
    if (!home.empty()) out.push_back({home / "domains", ".json"});
    std::size_t start = 0;
    while (start <= plugin_dirs.size()) {
        const std::size_t end = plugin_dirs.find(';', start);
        const std::string dir = plugin_dirs.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (!dir.empty()) out.push_back({fs::u8path(dir), ".domain.json"});
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return out;
}

std::vector<const DomainDefinition*> domain_chain(const DomainSet& domains, const DomainDefinition& root,
                                                  std::vector<std::string>& notes) {
    // Depth first, parents before the domain itself, each domain once.
    std::vector<const DomainDefinition*> out;
    std::set<std::string> visited;
    std::vector<std::string> path;
    auto visit = [&](auto&& self, const DomainDefinition& d) -> void {
        if (std::find(path.begin(), path.end(), d.id) != path.end()) {
            notes.push_back("\"extends\" loops back to \"" + d.id + "\"; the loop is cut");
            return;
        }
        if (!visited.insert(d.id).second) return;
        path.push_back(d.id);
        for (const auto& parent : d.extends) {
            const DomainDefinition* p = domains.find(parent);
            if (p == nullptr) notes.push_back("\"" + d.id + "\" extends unknown domain \"" + parent + "\"");
            else self(self, *p);
        }
        out.push_back(&d);
        path.pop_back();
    };
    visit(visit, root);
    return out;
}

PluginPlan plan_plugins(const DomainSet& domains, const std::string& domain,
                        const std::vector<std::string>& profile_plugins, const std::vector<std::string>& loaded) {
    PluginPlan plan;
    plan.domain = domain;
    if (domain.empty() && profile_plugins.empty()) {
        plan.notes.push_back("no domain and no plugins in the profile: every loaded plugin is used");
        plan.enabled = loaded;
        return plan;
    }
    if (!domain.empty()) {
        const DomainDefinition* root = domains.find(domain);
        if (root == nullptr) {
            plan.notes.push_back("unknown domain \"" + domain + "\": every loaded plugin is used");
            plan.enabled = loaded;
            return plan;
        }
        for (const DomainDefinition* d : domain_chain(domains, *root, plan.notes))
            for (const auto& id : d->plugins) push_unique(plan.wanted, id);
    }
    for (const auto& id : profile_plugins) push_unique(plan.wanted, id);
    plan.curated = true;
    const std::set<std::string> wanted(plan.wanted.begin(), plan.wanted.end());
    for (const auto& id : loaded)
        if (wanted.count(id) != 0) push_unique(plan.enabled, id);
    const std::set<std::string> have(loaded.begin(), loaded.end());
    for (const auto& id : plan.wanted)
        if (have.count(id) == 0) plan.missing.push_back(id);
    return plan;
}

jsonm::JsonValue plan_json(const PluginPlan& plan) {
    auto list = [](const std::vector<std::string>& v) {
        jsonm::JsonValue a = jsonm::JsonValue::make_array();
        for (const auto& s : v) a.push(jsonm::JsonValue::make_string(s));
        return a;
    };
    jsonm::JsonValue out = jsonm::JsonValue::make_object();
    out.set("curated", jsonm::JsonValue::make_bool(plan.curated));
    out.set("domain", jsonm::JsonValue::make_string(plan.domain));
    out.set("wanted", list(plan.wanted));
    out.set("enabled", list(plan.enabled));
    out.set("missing", list(plan.missing));
    out.set("notes", list(plan.notes));
    return out;
}

} // namespace ergo::studio::project
