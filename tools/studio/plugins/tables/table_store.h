#pragma once
/// A data table's file and its versions (spec/feature/tool/data-tables.md).
///
/// The table is one JSON Lines file. Every save writes the new rows as a version first:
///   <file's folder>/.versions/<table id>/<yyyymmdd-hhmmss>-<slug>.jsonl       (the rows)
///   <file's folder>/.versions/<table id>/<yyyymmdd-hhmmss>-<slug>.meta.json   ({name, note, created, rows})
/// and then replaces the file. A version is never rewritten (the same scheme as the tuning
/// versions), so a restore is a new save of an old version's rows: history only moves forward
/// and a repository can track the folder.
#include "ergo/studio/host/data_table.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::plugins::tables {

struct TableVersion {
    std::string id;   ///< file stem
    std::string name, note, created;
    std::size_t rows = 0;
};

class TableStore {
public:
    /// The folder that keeps `table_id`'s versions for the table file `file`.
    static std::filesystem::path versions_dir(const std::filesystem::path& file, const std::string& table_id);

    /// The file's text ("" when it does not exist yet); nullopt with `err` when it cannot be read.
    std::optional<std::string> read(const std::filesystem::path& file, std::string& err) const;

    /// Writes `rows` as a new version, then as the table file (through a temporary file).
    /// Returns the version id. `created` is the ISO time to record.
    std::optional<std::string> save(const host::TableSchema& schema, const std::filesystem::path& file,
                                    const std::vector<host::TableRow>& rows, const std::string& name,
                                    const std::string& note, const std::string& created, std::string& err) const;

    /// Newest first.
    std::vector<TableVersion> versions(const std::filesystem::path& file, const std::string& table_id) const;
    /// A version's text; nullopt with `err` for an unknown or unsafe id.
    std::optional<std::string> version_text(const std::filesystem::path& file, const std::string& table_id,
                                            const std::string& version, std::string& err) const;
};

/// True for a version id or a path part the store will use (ASCII letters, digits, '-', '_', '.').
bool safe_id(const std::string& id);

} // namespace ergo::studio::plugins::tables
