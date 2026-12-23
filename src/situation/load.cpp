// Reading a situation dir (from disk or from memory) into a Set + AssetLock + findings.

#include "ergo/situation/load.h"

#include "set_parse.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace ergo::situation {

namespace {

namespace fs    = std::filesystem;
namespace jsonm = ::ergo::common::jsonm;
using detail::make_finding;

constexpr std::size_t kMaxFilesPerDir = 2048;

bool ends_with(const std::string& text, const char* suffix) {
    const std::string s(suffix);
    return text.size() >= s.size() && text.compare(text.size() - s.size(), s.size(), s) == 0;
}

/// Parse one file as an object of the expected schema. Reports SIT-C09 and returns false otherwise.
bool open_document(const MemoryFile& file, const char* schema, jsonm::JsonValue& root,
                   std::vector<Finding>& findings) {
    if (!detail::parse_object(file.text, kMaxSetFileBytes, root)) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", file.path,
                                        "not a JSON object (or larger than 1 MiB)"));
        return false;
    }
    const std::string found = detail::string_member(root, "schema");
    if (found != schema) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", file.path,
                                        "schema is '" + found + "', expected " + schema));
        return false;
    }
    return true;
}

const MemoryFile* find_file(const std::vector<MemoryFile>& files, const char* path) {
    for (const MemoryFile& file : files) {
        if (file.path == path) return &file;
    }
    return nullptr;
}

void read_definitions(const std::vector<const MemoryFile*>& files, Set& set, std::vector<Finding>& findings) {
    for (const MemoryFile* file : files) {
        if (set.definitions.size() >= kMaxDefinitions) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", file->path,
                                            "more than " + std::to_string(kMaxDefinitions) + " definitions"));
            return;
        }
        jsonm::JsonValue root;
        if (!open_document(*file, "ergo-situation-v1", root, findings)) continue;
        Definition def;
        if (detail::read_definition(root, file->path, def, findings)) set.definitions.push_back(std::move(def));
    }
}

void read_stages(const std::vector<const MemoryFile*>& files, Set& set, std::vector<Finding>& findings) {
    for (const MemoryFile* file : files) {
        if (set.stages.size() >= kMaxStages) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", file->path,
                                            "more than " + std::to_string(kMaxStages) + " stage recipes"));
            return;
        }
        StageRecipe recipe;
        std::string err;
        if (!parse_stage_recipe(file->text, recipe, err)) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", file->path, err));
            continue;
        }
        set.stages.push_back(std::move(recipe));
    }
}

/// Read one regular file under `root` (already listed from it). False when it is too large or unreadable.
bool read_file(const fs::path& path, std::string& out) {
    std::error_code ec;
    const auto size = fs::file_size(path, ec);
    if (ec || size > kMaxSetFileBytes) return false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    out.resize(static_cast<std::size_t>(size));
    in.read(out.data(), static_cast<std::streamsize>(out.size()));
    return static_cast<std::size_t>(in.gcount()) == out.size();
}

/// The regular files directly in `dir` whose name ends with `suffix`, sorted by name.
void list_files(const fs::path& dir, const char* suffix, const std::string& prefix, std::vector<MemoryFile>& out,
                std::vector<Finding>& findings) {
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return;
    std::vector<fs::path> paths;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        // Symlinks are skipped: a link could point outside the situation dir.
        if (it->is_symlink(ec) || !it->is_regular_file(ec)) continue;
        if (!ends_with(it->path().filename().string(), suffix)) continue;
        paths.push_back(it->path());
        if (paths.size() > kMaxFilesPerDir) break;
    }
    std::sort(paths.begin(), paths.end());
    for (const fs::path& path : paths) {
        MemoryFile file;
        file.path = prefix + path.filename().string();
        if (!read_file(path, file.text)) {
            findings.push_back(make_finding(Severity::Error, "SIT-C09", "", file.path,
                                            "could not be read (or larger than 1 MiB)"));
            continue;
        }
        out.push_back(std::move(file));
    }
}

void finish(LoadResult& result) {
    std::vector<Finding> checks = check_set(*result.set, result.lock.get());
    result.findings.insert(result.findings.end(), std::make_move_iterator(checks.begin()),
                           std::make_move_iterator(checks.end()));
    result.set->sealed_ok = !has_errors(result.findings);
}

} // namespace

LoadResult load_set_from_memory(const std::vector<MemoryFile>& files) {
    LoadResult result;
    result.set  = std::make_shared<Set>();
    result.lock = std::make_shared<AssetLock>();
    Set&                  set      = *result.set;
    std::vector<Finding>& findings = result.findings;

    jsonm::JsonValue root;
    if (const MemoryFile* file = find_file(files, "set.json")) {
        if (open_document(*file, "ergo-situation-set-v1", root, findings)) {
            detail::read_set_object(root, file->path, set, findings);
        }
    } else {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", "set.json", "the file is missing"));
    }
    if (const MemoryFile* file = find_file(files, "keys.json")) {
        if (open_document(*file, "ergo-situation-keys-v1", root, findings)) {
            detail::read_keys(root.find("keys"), file->path, set, findings);
        }
    } else {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", "keys.json", "the file is missing"));
    }
    if (const MemoryFile* file = find_file(files, "facts.json")) {
        if (open_document(*file, "ergo-situation-facts-v1", root, findings)) {
            detail::read_facts(root.find("facts"), file->path, set, findings);
        }
    }
    if (const MemoryFile* file = find_file(files, "assets.lock.json")) {
        parse_lock(file->text, *result.lock, findings);
    }

    std::vector<const MemoryFile*> definitions, stages;
    for (const MemoryFile& file : files) {
        if (file.path.rfind("situations/", 0) == 0 && ends_with(file.path, ".situation.json")) {
            definitions.push_back(&file);
        } else if (file.path.rfind("stages/", 0) == 0 && ends_with(file.path, ".stage.json")) {
            stages.push_back(&file);
        }
    }
    const auto by_path = [](const MemoryFile* a, const MemoryFile* b) { return a->path < b->path; };
    std::sort(definitions.begin(), definitions.end(), by_path);
    std::sort(stages.begin(), stages.end(), by_path);
    read_definitions(definitions, set, findings);
    read_stages(stages, set, findings);

    finish(result);
    return result;
}

LoadResult load_set_from_dir(const std::string& dir) {
    std::vector<MemoryFile> files;
    std::vector<Finding>    findings;
    const fs::path          root = fs::u8path(dir);
    std::error_code         ec;
    if (!fs::is_directory(root, ec)) {
        findings.push_back(make_finding(Severity::Error, "SIT-C09", "", dir, "the situation dir does not exist"));
    } else {
        for (const char* name : {"set.json", "keys.json", "facts.json", "assets.lock.json"}) {
            const fs::path path = root / name;
            if (fs::is_symlink(path, ec) || !fs::is_regular_file(path, ec)) continue;
            MemoryFile file;
            file.path = name;
            if (!read_file(path, file.text)) {
                findings.push_back(make_finding(Severity::Error, "SIT-C09", "", name,
                                                "could not be read (or larger than 1 MiB)"));
                continue;
            }
            files.push_back(std::move(file));
        }
        list_files(root / "situations", ".situation.json", "situations/", files, findings);
        list_files(root / "stages", ".stage.json", "stages/", files, findings);
    }
    LoadResult result = load_set_from_memory(files);
    if (!findings.empty()) {
        result.findings.insert(result.findings.begin(), findings.begin(), findings.end());
        result.set->sealed_ok = false;
    }
    return result;
}

} // namespace ergo::situation
