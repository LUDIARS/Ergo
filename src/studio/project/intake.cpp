#include "ergo/studio/project/intake.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <optional>
#include <system_error>

namespace ergo::studio::project {

namespace fs    = std::filesystem;
namespace jsonm = ergo::common::jsonm;

namespace {

bool valid_check_id(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    return std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

/// A relative "/"-separated path that stays under the root: no leading '/', no drive,
/// no backslash, no "." or ".." part, no empty part.
bool safe_relative(const std::string& path) {
    if (path.empty() || path.size() > 512) return false;
    if (path.find('\\') != std::string::npos || path.find(':') != std::string::npos) return false;
    if (path.front() == '/') return false;
    size_t start = 0;
    while (true) {
        const size_t slash = path.find('/', start);
        const std::string part = path.substr(start, slash == std::string::npos ? std::string::npos : slash - start);
        if (part.empty() || part == "." || part == "..") return false;
        if (slash == std::string::npos) return true;
        start = slash + 1;
    }
}

bool read_strings(const jsonm::JsonValue& obj, const char* key, std::vector<std::string>& out, std::string& err) {
    const jsonm::JsonValue* list = obj.find(key);
    if (list == nullptr) return true;
    if (!list->is_array()) {
        err = std::string("\"") + key + "\" must be an array of strings";
        return false;
    }
    for (const auto& item : *list->a) {
        if (!item.is_string() || item.s.empty()) {
            err = std::string("\"") + key + "\" holds a value that is not a string";
            return false;
        }
        out.push_back(item.s);
    }
    return true;
}

std::string text_of(const jsonm::JsonValue& obj, const char* key) {
    const jsonm::JsonValue* v = obj.find(key);
    return v != nullptr && v->is_string() ? v->s : std::string();
}

std::optional<IntakeCheck> parse_check(const jsonm::JsonValue& item, const std::string& domain, std::string& err) {
    if (!item.is_object()) {
        err = "a check must be an object";
        return std::nullopt;
    }
    IntakeCheck c;
    c.domain = domain;
    c.id = text_of(item, "id");
    if (!valid_check_id(c.id)) {
        err = "a check needs an \"id\" of [a-z0-9_-]";
        return std::nullopt;
    }
    const std::string where = "check \"" + c.id + "\": ";
    c.title = text_of(item, "title");
    if (c.title.empty()) c.title = c.id;
    if (!read_strings(item, "any_of", c.any_of, err)) {
        err = where + err;
        return std::nullopt;
    }
    for (const auto& p : c.any_of) {
        if (!safe_relative(p)) {
            err = where + "\"" + p + "\" is not a relative path under the root";
            return std::nullopt;
        }
    }
    if (!read_strings(item, "styles", c.styles, err)) {
        err = where + err;
        return std::nullopt;
    }
    for (const auto& s : c.styles) {
        if (!parse_style(s)) {
            err = where + "unknown style \"" + s + "\"";
            return std::nullopt;
        }
    }
    const std::string make = text_of(item, "make");
    if (make == "template") c.make = IntakeMake::template_files;
    else if (make == "ai") c.make = IntakeMake::ai;
    else if (make == "external") c.make = IntakeMake::external;
    else {
        err = where + "\"make\" must be template, ai or external";
        return std::nullopt;
    }
    c.how = text_of(item, "how");
    if (const jsonm::JsonValue* files = item.find("files"); files != nullptr) {
        if (!files->is_array()) {
            err = where + "\"files\" must be an array";
            return std::nullopt;
        }
        for (const auto& f : *files->a) {
            IntakeFile file{f.is_object() ? text_of(f, "path") : std::string(),
                            f.is_object() ? text_of(f, "text") : std::string()};
            if (file.path.empty()) {
                err = where + "each file needs a \"path\"";
                return std::nullopt;
            }
            c.files.push_back(std::move(file));
        }
    }
    if (c.make == IntakeMake::template_files && c.files.empty()) {
        err = where + "make = template needs \"files\"";
        return std::nullopt;
    }
    if (c.make == IntakeMake::template_files && c.any_of.empty()) {
        err = where + "make = template needs \"any_of\" (what to look for before writing)";
        return std::nullopt;
    }
    return c;
}

std::string slug_of(const std::string& name) {
    std::string out;
    for (char c : name) {
        const bool keep = std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_';
        if (keep) out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (!out.empty() && out.back() != '-') out += '-';
        if (out.size() >= 48) break;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "project" : out;
}

std::string fill(const std::string& text, const IntakeProject& project) {
    const std::pair<const char*, std::string> vars[] = {
        {"{name}", project.name}, {"{slug}", slug_of(project.name)}, {"{style}", project.style}};
    std::string out;
    out.reserve(text.size());
    for (size_t i = 0; i < text.size();) {
        bool replaced = false;
        for (const auto& [key, value] : vars) {
            const size_t n = std::char_traits<char>::length(key);
            if (text.compare(i, n, key) == 0) {
                out += value;
                i += n;
                replaced = true;
                break;
            }
        }
        if (!replaced) out += text[i++];
    }
    return out;
}

} // namespace

std::vector<IntakeCheck> parse_intake(const jsonm::JsonValue& array, const std::string& domain,
                                      std::vector<std::string>& errors) {
    std::vector<IntakeCheck> out;
    if (!array.is_array()) return out;
    for (const auto& item : *array.a) {
        std::string err;
        auto check = parse_check(item, domain, err);
        if (!check) {
            errors.push_back("domain \"" + domain + "\" intake: " + err);
            continue;
        }
        auto same = std::find_if(out.begin(), out.end(), [&](const IntakeCheck& c) { return c.id == check->id; });
        if (same != out.end()) {
            errors.push_back("domain \"" + domain + "\" intake: check \"" + check->id + "\" twice; the second is dropped");
            continue;
        }
        out.push_back(std::move(*check));
    }
    return out;
}

std::vector<IntakeCheck> intake_checks(const DomainSet& domains, const std::string& domain,
                                       std::vector<std::string>& errors) {
    std::vector<IntakeCheck> out;
    const DomainDefinition* root = domains.find(domain);
    if (root == nullptr) return out;
    for (const DomainDefinition* d : domain_chain(domains, *root, errors)) {
        for (auto& check : parse_intake(d->intake, d->id, errors)) {
            auto same = std::find_if(out.begin(), out.end(), [&](const IntakeCheck& c) { return c.id == check.id; });
            if (same != out.end()) *same = std::move(check);
            else out.push_back(std::move(check));
        }
    }
    return out;
}

std::vector<IntakeItem> inspect_intake(const std::vector<IntakeCheck>& checks, const FileProbe& probe,
                                       const IntakeProject& project) {
    std::vector<IntakeItem> out;
    for (const auto& check : checks) {
        IntakeItem item{check, IntakeState::missing, {}};
        if (!check.styles.empty() &&
            std::find(check.styles.begin(), check.styles.end(), project.style) == check.styles.end()) {
            item.state = IntakeState::not_applicable;
        } else if (check.any_of.empty()) {
            item.state = IntakeState::elsewhere;
        } else {
            for (const auto& pattern : check.any_of) {
                const std::string p = fill(pattern, project);
                if (probe.exists(p)) {
                    item.found = p;
                    break;
                }
            }
            if (!item.found.empty()) item.state = IntakeState::present;
            else if (check.make == IntakeMake::template_files) item.state = IntakeState::creatable;
        }
        out.push_back(std::move(item));
    }
    return out;
}

std::vector<IntakeFile> intake_files(const std::vector<IntakeItem>& items, const std::vector<std::string>& ids,
                                     const FileProbe& probe, const IntakeProject& project,
                                     std::vector<std::string>& errors) {
    std::vector<IntakeFile> out;
    for (const auto& item : items) {
        if (item.state != IntakeState::creatable) continue;
        if (!ids.empty() && std::find(ids.begin(), ids.end(), item.check.id) == ids.end()) continue;
        for (const auto& f : item.check.files) {
            IntakeFile file{fill(f.path, project), fill(f.text, project)};
            if (!safe_relative(file.path)) {
                errors.push_back("check \"" + item.check.id + "\": \"" + file.path + "\" leaves the project root");
                continue;
            }
            if (probe.exists(file.path)) continue;
            const bool repeat = std::any_of(out.begin(), out.end(), [&](const IntakeFile& o) { return o.path == file.path; });
            if (!repeat) out.push_back(std::move(file));
        }
    }
    return out;
}

std::vector<std::string> write_intake_files(const fs::path& root, const std::vector<IntakeFile>& files,
                                            std::vector<std::string>& errors) {
    std::vector<std::string> written;
    for (const auto& f : files) {
        if (!safe_relative(f.path)) {
            errors.push_back(f.path + ": leaves the project root");
            continue;
        }
        const fs::path target = root / fs::u8path(f.path);
        std::error_code ec;
        if (fs::exists(target, ec)) {
            errors.push_back(f.path + ": already there; left as it is");
            continue;
        }
        fs::create_directories(target.parent_path(), ec);
        if (ec) {
            errors.push_back(f.path + ": " + ec.message());
            continue;
        }
        std::ofstream out(target, std::ios::binary);
        out.write(f.text.data(), static_cast<std::streamsize>(f.text.size()));
        out.close();
        if (!out) {
            errors.push_back(f.path + ": could not be written");
            continue;
        }
        written.push_back(f.path);
    }
    return written;
}

const char* intake_state_name(IntakeState state) {
    switch (state) {
    case IntakeState::present:        return "present";
    case IntakeState::creatable:      return "creatable";
    case IntakeState::missing:        return "missing";
    case IntakeState::not_applicable: return "not_applicable";
    case IntakeState::elsewhere:      return "elsewhere";
    }
    return "missing";
}

const char* intake_make_name(IntakeMake make) {
    switch (make) {
    case IntakeMake::template_files: return "template";
    case IntakeMake::ai:             return "ai";
    case IntakeMake::external:       return "external";
    }
    return "external";
}

jsonm::JsonValue intake_json(const std::vector<IntakeItem>& items) {
    jsonm::JsonValue out = jsonm::JsonValue::make_array();
    for (const auto& item : items) {
        jsonm::JsonValue o = jsonm::JsonValue::make_object();
        o.set("id", jsonm::JsonValue::make_string(item.check.id));
        o.set("title", jsonm::JsonValue::make_string(item.check.title));
        o.set("domain", jsonm::JsonValue::make_string(item.check.domain));
        o.set("state", jsonm::JsonValue::make_string(intake_state_name(item.state)));
        o.set("found", jsonm::JsonValue::make_string(item.found));
        o.set("make", jsonm::JsonValue::make_string(intake_make_name(item.check.make)));
        o.set("how", jsonm::JsonValue::make_string(item.check.how));
        jsonm::JsonValue files = jsonm::JsonValue::make_array();
        for (const auto& f : item.check.files) files.push(jsonm::JsonValue::make_string(f.path));
        o.set("files", std::move(files));
        out.push(std::move(o));
    }
    return out;
}

} // namespace ergo::studio::project
