// Reading what an analysis needs, writing what it gives, comparing with what is expected. Every
// path goes through contained_files.h, so nothing outside the root is read or written.

#include "ergo/situation/analysis.h"

#include "contained_files.h"
#include "contained_write.h"
#include "ergo/situation/load.h"
#include "set_parse.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <system_error>
#include <utility>

namespace ergo::situation {

namespace {

namespace fs = std::filesystem;
using detail::make_finding;

constexpr std::size_t kMaxListedFiles = 10000;

class RootReader {
public:
    RootReader(const std::string& root, std::vector<Finding>& findings) : root_(root), findings_(findings) {}

    bool resolve(const std::string& relative, fs::path& out) const {
        std::string err;
        return detail::resolve_under(root_, relative, out, err) || fail("PTH-C01", relative, err);
    }

    bool read(const std::string& relative, std::size_t max_bytes, std::string& out) const {
        fs::path    path;
        std::string err;
        return resolve(relative, path) &&
               (detail::read_text_file(path, max_bytes, out, err) || fail("PTH-C02", relative, err));
    }

    bool fail(const char* code, const std::string& where, const std::string& message) const {
        findings_.push_back(make_finding(Severity::Error, code, "", where, message));
        return false;
    }

private:
    const std::string&    root_;
    std::vector<Finding>& findings_;
};

/// The layers, keys and facts of a situation dir. Broken definitions in it do not matter here.
bool load_frame(const RootReader& reader, const std::string& dir, Set& out, std::vector<Finding>& findings) {
    fs::path path;
    if (!reader.resolve(dir, path)) return false;
    LoadResult loaded = load_set_from_dir(path.u8string());
    bool       usable = true;
    for (const Finding& finding : loaded.findings) {
        const bool frame = finding.path.rfind("situations/", 0) != 0 && finding.path.rfind("stages/", 0) != 0 &&
                           finding.situation.empty();
        if (!frame || finding.severity != Severity::Error) continue;
        findings.push_back(finding);
        usable = false;
    }
    out = std::move(*loaded.set);
    return usable;
}

bool folder_under(const std::string& root, const std::string& relative, fs::path& out, std::string& err) {
    std::error_code ec;
    if (!fs::is_directory(fs::u8path(root), ec)) {
        err = "the root folder does not exist";
        return false;
    }
    return detail::resolve_under(root, relative, out, err);
}

/// The files below `dir` as relative paths with '/', links skipped, sorted.
std::vector<std::string> list_below(const fs::path& dir) {
    std::vector<std::string> out;
    std::error_code          ec;
    if (!fs::is_directory(dir, ec)) return out;
    for (fs::recursive_directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (it->is_symlink(ec) || !it->is_regular_file(ec)) continue;
        out.push_back(it->path().lexically_relative(dir).generic_u8string());
        if (out.size() >= kMaxListedFiles) break;
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::string without_cr(std::string text) {
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

} // namespace

bool load_analysis(const std::string& root, const std::string& config_file, const AnalysisOverrides& overrides,
                   AnalysisInput& out, std::vector<Finding>& findings) {
    out = AnalysisInput{};
    const RootReader reader(root, findings);
    std::string      text;
    if (!reader.read(config_file, 1024 * 1024, text)) return false;
    if (!parse_analysis_config(text, out.config, findings)) return false;
    if (!overrides.trace.empty()) out.config.trace = overrides.trace;
    if (!overrides.cards.empty()) out.config.cards = overrides.cards;
    if (!overrides.answers.empty()) out.config.answers = overrides.answers;
    if (!overrides.out.empty()) out.config.out = overrides.out;

    if (!reader.read(out.config.vocabulary, 4 * 1024 * 1024, text)) return false;
    if (!parse_vocabulary(text, out.vocabulary, findings)) return false;
    if (!load_frame(reader, out.config.situation, out.set, findings)) return false;
    fs::path trace_path;
    if (!reader.resolve(out.config.trace, trace_path)) return false;
    if (!load_trace(root, out.config.trace, out.trace, findings)) return false;
    if (out.trace.rows.empty()) return reader.fail("TRC-C01", out.config.trace, "the trace has no moment");
    if (!reader.read(out.config.cards, kMaxCardsBytes, out.cards)) return false;
    if (out.config.answers.empty()) return true;
    if (!reader.read(out.config.answers, 4 * 1024 * 1024, text)) return false;
    return parse_boundary_answers(text, out.answers, findings);
}

bool write_analysis(const std::string& root, const std::string& out, const std::vector<AnalysisFile>& files,
                    std::vector<std::string>& leftovers, std::string& err) {
    fs::path dir;
    if (!folder_under(root, out, dir, err)) return false;
    std::error_code ec;
    if (fs::exists(dir / "set.json", ec)) {
        err = "'" + out + "' holds a situation set in use; choose another folder for drafts";
        return false;
    }
    for (const AnalysisFile& file : files) {
        if (!detail::write_contained_file(root, out + "/" + file.path, file.text, err)) return false;
    }
    leftovers = list_below(dir);
    leftovers.erase(std::remove_if(leftovers.begin(), leftovers.end(),
                                   [&files](const std::string& path) {
                                       return std::any_of(files.begin(), files.end(), [&path](const AnalysisFile& file) {
                                           return file.path == path;
                                       });
                                   }),
                    leftovers.end());
    return true;
}

bool compare_analysis(const std::string& root, const std::string& expected, const std::vector<AnalysisFile>& files,
                      std::vector<std::string>& differences, std::string& err) {
    fs::path dir;
    if (!folder_under(root, expected, dir, err)) return false;
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) {
        err = "'" + expected + "' does not exist";
        return false;
    }
    std::map<std::string, const AnalysisFile*> given;
    for (const AnalysisFile& file : files) given.emplace(file.path, &file);
    for (const std::string& path : list_below(dir)) {
        const auto it = given.find(path);
        if (it == given.end()) {
            differences.push_back("expected but not produced: " + path);
            continue;
        }
        std::string text;
        if (!detail::read_text_file(dir / fs::u8path(path), kMaxCardsBytes, text, err)) return false;
        if (without_cr(std::move(text)) != it->second->text) differences.push_back("different: " + path);
        given.erase(it);
    }
    for (const auto& item : given) differences.push_back("produced but not expected: " + item.first);
    return true;
}

} // namespace ergo::situation
