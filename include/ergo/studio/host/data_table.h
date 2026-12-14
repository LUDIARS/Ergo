#pragma once
/// Data tables (spec/feature/tool/data-tables.md): a plugin declares the shape of the data
/// assets it tunes (columns with type, unit, range, default), and the Studio reads, checks,
/// edits, versions and compares the rows without a screen per table.
///
/// Rows are stored as JSON Lines: one JSON object per line, the key column first, then the
/// columns in declared order. A row that does not fit the shape (wrong type, out of range,
/// a required cell missing, an unknown column, a repeated key) is refused on reading, with
/// the line and the column.
#include "ergo/common/json_min.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::host {

using ergo::common::jsonm::JsonValue;

enum class ColumnType { number, integer, text, boolean, choice };

const char*               column_type_name(ColumnType t);
std::optional<ColumnType> parse_column_type(const std::string& name);

struct TableColumn {
    std::string               name;          ///< [A-Za-z0-9_.]+, unique in the table
    ColumnType                type = ColumnType::number;
    std::string               unit;          ///< shown beside the value ("px", "s", ...)
    std::optional<double>     min, max;      ///< number / integer only
    JsonValue                 default_value; ///< null = none
    bool                      required = false;
    std::string               description;
    std::vector<std::string>  choices;       ///< choice only
    /// The ergo_bind variable that holds this cell in a running app ("" = none). "{key}" stands for
    /// the row's key, e.g. "balance.{key}.hp"; without "{key}" every row compares with one variable.
    std::string               bind;
};

struct TableSchema {
    std::string              id;      ///< "<plugin>.<table>", [a-z0-9_.-]+
    std::string              title;
    std::string              key;     ///< the key column's name (text, required, unique)
    std::vector<TableColumn> columns; ///< not including the key column
    std::string              description;

    const TableColumn* column(const std::string& name) const;
};

/// What a plugin implements to own tables. tables() may change while the Studio runs (a schema
/// built from what a running game publishes); it is read again on every use.
class IPluginDataTable {
public:
    virtual ~IPluginDataTable() = default;
    virtual std::vector<TableSchema> tables() const = 0;
};

/// A schema problem (duplicate column, bad id, a default outside its own range, ...), or "".
std::string check_schema(const TableSchema& schema);

struct CellError {
    std::size_t line = 0;   ///< 1-based line of the file (0 = not from a file)
    std::string key;        ///< the row's key ("" when it has none)
    std::string column;     ///< "" for the whole row
    std::string why;
};

/// One row: key -> value for the key column and every column that has a value.
using TableRow = common::jsonm::JsonObject;

struct TableRows {
    std::vector<TableRow>  rows;     ///< the rows that fit, in file order
    std::vector<CellError> errors;   ///< the rows that did not, and why
};

/// Checks one row (pure). Missing optional cells are fine; a missing cell with a default is filled.
std::vector<CellError> check_row(const TableSchema& schema, TableRow& row);

/// Reads JSON Lines text (blank lines are skipped). Rows with errors are left out of `rows`.
TableRows parse_rows(const TableSchema& schema, const std::string& text);
/// Checks rows given as JSON (an array of objects, e.g. from the editor). Same rules as parse_rows,
/// with line = the row's index + 1.
TableRows check_rows(const TableSchema& schema, const JsonValue& rows);
/// One line per row: the key first, then the columns in declared order (stable diffs).
std::string serialize_rows(const TableSchema& schema, const std::vector<TableRow>& rows);

/// {id, title, key, description, columns: [{name, type, unit, min, max, default, required, description, choices, bind}]}
JsonValue schema_json(const TableSchema& schema);
JsonValue rows_json(const std::vector<TableRow>& rows);
JsonValue errors_json(const std::vector<CellError>& errors);

/// Cells that differ between two versions: [{key, column, before, after}] with column "" for a
/// row added (before null) or removed (after null).
JsonValue diff_rows(const TableSchema& schema, const std::vector<TableRow>& before, const std::vector<TableRow>& after);

/// The running app's value of a bound variable (nullopt = not bound now).
using LiveLookup = std::function<std::optional<JsonValue>(const std::string& variable)>;

/// Every bound cell against the running app: [{key, column, variable, table, live, same}]
/// (live null and same false when the variable is not bound now).
JsonValue compare_live(const TableSchema& schema, const std::vector<TableRow>& rows, const LiveLookup& live);

/// The variable name of `column` for the row `key` ("" when the column is not bound).
std::string bound_variable(const TableColumn& column, const std::string& key);

} // namespace ergo::studio::host
