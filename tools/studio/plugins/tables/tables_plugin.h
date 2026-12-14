#pragma once
/// "tables" plugin: every data table the plugins in use declare (IPluginDataTable,
/// spec/feature/tool/data-tables.md), read from the open project's files, checked against the
/// declared shape, edited, saved as versions, restored and compared with the running app.
///   GET  /api/health
///   GET  /api/tables                         [{id, title, plugin, file, rows, errors}]
///   GET  /api/table?id=                      {schema, plugin, file, rows, errors}
///   POST /api/table      {id, rows, name, note}     check, then save a version and the file (422 with
///                                                   the errors when a row does not fit; 403 from the remote gate)
///   GET  /api/versions?id=                   {versions: [{id, name, note, created, rows}]}
///   GET  /api/version?id=&version=           {rows, errors, diff}  (diff = the version against the file)
///   POST /api/restore    {id, version}       save that version's rows again (a new version)
///   GET  /api/live?id=                       {cells: [{key, column, variable, table, live, same}]}
/// Where a table's file is: the profile's "tables" entry for the id (relative to its root), else
/// <studio home>/tables/<profile name>/<id>.jsonl.
#include "table_store.h"
#include "../common/profile_source.h"

#include "ergo/studio/host/data_table.h"
#include "ergo/studio/host/plugin.h"

#include <functional>
#include <memory>
#include <mutex>

namespace ergo::studio::plugins::tables {

struct OwnedTable {
    std::string       plugin;   ///< the plugin that declared it
    host::TableSchema schema;
};

/// The tables of `plugins` (their IPluginDataTable), in plugin order. A schema that fails
/// check_schema() or repeats an id goes to `errors` instead.
std::vector<OwnedTable> collect_tables(const std::vector<host::IPlugin*>& plugins, std::vector<std::string>& errors);

/// Where the plugin gets the tables from: set once the plugin host exists (the host is made
/// after the plugins), read on every request.
class TableSources {
public:
    using Fn = std::function<std::vector<host::IPlugin*>()>;
    void attach(Fn plugins);
    std::vector<OwnedTable> tables(std::vector<std::string>& errors) const;

private:
    mutable std::mutex mtx_;
    Fn                 plugins_;
};

class TablesPlugin final : public host::IPlugin, public host::IPluginHttp, public host::IPluginHealth {
public:
    TablesPlugin(std::shared_ptr<TableSources> sources, std::shared_ptr<const IProfileSource> profiles,
                 std::string studio_home, host::LiveLookup live, host::LogFn log);

    const host::PluginInfo& info() const override { return info_; }
    host::IPluginHttp*      http() override { return this; }
    host::IPluginHealth*    health() override { return this; }

    net::HttpResponse handle(const net::HttpRequest& req, const std::string& sub_path) override;
    JsonValue         snapshot() const override;

    /// The table's file for the open project (empty with `err` when there is nowhere to keep it).
    std::filesystem::path file_of(const std::string& table_id, std::string& err) const;

private:
    std::optional<OwnedTable> find(const std::string& id) const;
    net::HttpResponse         save(const net::HttpRequest& req);
    net::HttpResponse         restore(const net::HttpRequest& req);

    host::PluginInfo                      info_;
    std::shared_ptr<TableSources>         sources_;
    std::shared_ptr<const IProfileSource> profiles_;
    std::string                           home_;
    host::LiveLookup                      live_;
    host::LogFn                           log_;
    TableStore                            store_;
    std::mutex                            write_mtx_;   ///< one save at a time
};

std::unique_ptr<host::IPlugin> make_tables_plugin(std::shared_ptr<TableSources> sources,
                                                  std::shared_ptr<const IProfileSource> profiles,
                                                  const std::string& studio_home, host::LiveLookup live,
                                                  const host::LogFn& log);

} // namespace ergo::studio::plugins::tables
