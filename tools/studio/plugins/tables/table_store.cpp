#include "table_store.h"

#include "../common/json_parse.h"
#include "../tuning/tuning_store.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>

namespace ergo::studio::plugins::tables {
namespace fs = std::filesystem;

namespace {

/// "2026-11-11T08:00:00Z" -> "20261111-080000".
std::string stamp_of(const std::string& iso) {
    std::string digits;
    for (char c : iso)
        if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
    if (digits.size() < 14) digits.resize(14, '0');
    return digits.substr(0, 8) + "-" + digits.substr(8, 6);
}

bool write_file(const fs::path& file, const std::string& text, std::string& err) {
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    fs::path temp = file;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << text;
        if (!out.flush()) {
            err = temp.u8string() + ": cannot be written";
            return false;
        }
    }
    fs::rename(temp, file, ec);
    if (ec) {
        fs::remove(temp, ec);
        err = file.u8string() + ": cannot be replaced";
        return false;
    }
    return true;
}

std::optional<std::string> read_text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::string text_of(const JsonValue& v, const char* key) {
    const JsonValue* f = field(v, key);
    return f != nullptr && f->is_string() ? f->as_string() : std::string();
}

} // namespace

bool safe_id(const std::string& id) {
    return !id.empty() && id.size() <= 120 && id != "." && id != ".." &&
           std::all_of(id.begin(), id.end(), [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.';
           });
}

fs::path TableStore::versions_dir(const fs::path& file, const std::string& table_id) {
    return file.parent_path() / ".versions" / table_id;
}

std::optional<std::string> TableStore::read(const fs::path& file, std::string& err) const {
    std::error_code ec;
    if (!fs::exists(file, ec)) return std::string();
    auto text = read_text(file);
    if (!text) err = file.u8string() + ": cannot be read";
    return text;
}

std::optional<std::string> TableStore::save(const host::TableSchema& schema, const fs::path& file,
                                            const std::vector<host::TableRow>& rows, const std::string& name,
                                            const std::string& note, const std::string& created,
                                            std::string& err) const {
    if (!safe_id(schema.id)) {
        err = "bad table id";
        return std::nullopt;
    }
    const fs::path dir  = versions_dir(file, schema.id);
    const std::string base = stamp_of(created) + "-" + tuning::slug_of(name.empty() ? "save" : name);
    std::string id = base;
    std::error_code ec;
    for (int n = 2; fs::exists(dir / (id + ".jsonl"), ec); ++n) id = base + "-" + std::to_string(n);
    const std::string text = host::serialize_rows(schema, rows);
    const JsonValue meta = jobj({{"table", jstr(schema.id)},
                                 {"name", jstr(name)},
                                 {"note", jstr(note)},
                                 {"created", jstr(created)},
                                 {"rows", jnum(static_cast<double>(rows.size()))}});
    if (!write_file(dir / (id + ".jsonl"), text, err)) return std::nullopt;
    if (!write_file(dir / (id + ".meta.json"), to_json(meta) + "\n", err)) return std::nullopt;
    if (!write_file(file, text, err)) return std::nullopt;
    return id;
}

std::vector<TableVersion> TableStore::versions(const fs::path& file, const std::string& table_id) const {
    std::vector<TableVersion> out;
    const fs::path dir = versions_dir(file, table_id);
    std::error_code ec;
    if (!fs::is_directory(dir, ec)) return out;
    for (const auto& e : fs::directory_iterator(dir, ec)) {
        const std::string fname = e.path().filename().u8string();
        const std::string suffix = ".meta.json";
        if (fname.size() <= suffix.size() || fname.compare(fname.size() - suffix.size(), suffix.size(), suffix) != 0)
            continue;
        TableVersion v;
        v.id = fname.substr(0, fname.size() - suffix.size());
        if (const auto text = read_text(e.path())) {
            if (const auto meta = parse_json(*text)) {
                v.name    = text_of(*meta, "name");
                v.note    = text_of(*meta, "note");
                v.created = text_of(*meta, "created");
                if (const JsonValue* r = field(*meta, "rows"); r != nullptr && r->is_number())
                    v.rows = static_cast<std::size_t>(r->as_number());
            }
        }
        out.push_back(std::move(v));
    }
    std::sort(out.begin(), out.end(), [](const TableVersion& a, const TableVersion& b) { return a.id > b.id; });
    return out;
}

std::optional<std::string> TableStore::version_text(const fs::path& file, const std::string& table_id,
                                                    const std::string& version, std::string& err) const {
    if (!safe_id(version)) {
        err = "bad version id";
        return std::nullopt;
    }
    auto text = read_text(versions_dir(file, table_id) / (version + ".jsonl"));
    if (!text) err = "no version " + version;
    return text;
}

} // namespace ergo::studio::plugins::tables
