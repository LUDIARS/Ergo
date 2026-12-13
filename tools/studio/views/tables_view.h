#pragma once
/// Native tab of "tables" (spec/feature/tool/data-tables.md): the data tables of the plugins in
/// use; one table's rows as a grid of fields shaped by its columns (type, unit, range), the rows
/// that did not fit with their line and column, saving with a name and a note, the versions
/// (compare with the file, restore) and the cells that differ from the running app.
#include "api_view.h"

#include <map>
#include <string>
#include <vector>

namespace ergo::studio::views {

class TablesView final : public ApiView {
public:
    explicit TablesView(host::IPlugin& plugin);

protected:
    void render(ui::ViewBuilder& b) override;
    void on_first_show() override;

private:
    void open(const std::string& id);
    void take_loaded_rows();   ///< UI thread: copy the loaded table into the editable grid
    void render_grid(ui::ViewBuilder& b, const common::jsonm::JsonValue& schema);
    void render_errors(ui::ViewBuilder& b, const common::jsonm::JsonValue* errors, const std::string& title);
    void render_versions(ui::ViewBuilder& b);
    void render_live(ui::ViewBuilder& b);
    void save(const common::jsonm::JsonValue& schema);

    std::string                                     table_;      ///< the table shown
    std::vector<std::string>                        columns_;    ///< key first, then the columns
    std::vector<std::map<std::string, std::string>> rows_;       ///< the grid's text, per column
    bool                                            fresh_rows_ = false;   ///< set by the worker, taken by render
    std::string                                     name_, note_;
    std::string                                     compared_;
};

/// The cell text as JSON for a column type ("number", "integer", "text", "boolean", "choice");
/// null for an empty cell. Text that is not a number stays text (the server says why it does not fit).
common::jsonm::JsonValue cell_value(const std::string& type, const std::string& text);
/// A JSON cell as the grid shows it.
std::string cell_text(const common::jsonm::JsonValue& v);

} // namespace ergo::studio::views
