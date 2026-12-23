#pragma once
/// What the situation tab works out from the plugin's answers, kept apart from the drawing so it
/// can be tested without a window: why an operation on the game cannot be done now, the
/// definition a form describes, the values that were tried but not saved, and the text of a
/// condition tree and of a stage report. Spec: spec/feature/tool/situation.md.
#include "ergo/common/json_min.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace ergo::studio::views::situation_model {

using ergo::common::jsonm::JsonValue;

/// The game `app` of a `GET live` answer; with an empty `app`, the first game. Null when absent.
const JsonValue* find_game(const JsonValue& live, const std::string& app);

/// "" when the game `app` can do the live operation `op` now; otherwise the reason shown where
/// the button would be (no game connected, or the game's `hello` lacks the capability).
std::string blocked_reason(const JsonValue& live, const std::string& app, const std::string& op);

/// The connection id of the game `app` in a `GET live` answer; 0 when that game is not connected.
/// A game that leaves and comes back gets another id.
uint64_t connection_of(const JsonValue& live, const std::string& app);

/// "" when the game `app` runs the definitions that are saved in the folder (its `set_hash` is
/// the `set_hash` of `GET set`), when no game is connected, or when one side gave no hash.
/// Otherwise the line that says the game still runs another version: a save writes files only,
/// and the game keeps what it loaded until it is told to read the definitions again.
std::string stale_set_line(const JsonValue& set, const JsonValue& live, const std::string& app);

/// A JSON scalar as the text a field shows ("" for null).
std::string value_text(const JsonValue& value);
/// The text of a field as a value of a key's type ("number" / "bool" / "string"); nullopt when it does not fit.
std::optional<JsonValue> typed_value(const std::string& type, const std::string& text);

/// The editable parts of a definition, as the form's texts.
struct DefinitionFields {
    std::string                        title, layer, priority, summary;
    std::string                        tags;     ///< comma separated
    std::string                        when;     ///< JSON text; "" = no condition
    std::map<std::string, std::string> values;   ///< key -> text; "" = the definition does not write the key
};

/// The form texts of `definition` (the object `GET situation` answers).
DefinitionFields fields_of(const JsonValue& definition);

/// `base` with `fields` written into it. Members the form does not edit (needs, transitions,
/// unknown ones) are kept. `keys` is the `keys` list of `GET set`. nullopt with `err` when a
/// text does not fit (priority, the condition's JSON, a value of the wrong type).
std::optional<JsonValue> edited_definition(const JsonValue& base, const JsonValue& keys, const DefinitionFields& fields,
                                           std::string& err);

/// The values a running game took in a try and still shows: from "試す" until "試しをやめる", or
/// until that game leaves. What is only typed in a field is not part of it.
struct Try {
    uint64_t                           conn = 0;   ///< the connection the values were sent on (0 = no try)
    std::map<std::string, std::string> values;     ///< key -> text, as sent

    /// The game on `on_conn` took `sent`. A game keeps tried values key by key, so they add up;
    /// values that went to another connection are forgotten first.
    void took(uint64_t on_conn, const std::map<std::string, std::string>& sent);
    /// Forget the try unless its game is still the one connected as `conn_now`. True when a try was forgotten.
    bool end_unless(uint64_t conn_now);
    /// The game dropped the tried values, or the tab turned to another definition.
    void clear();
};

/// A key whose tried value differs from the saved one.
struct TriedValue {
    std::string key, saved, tried;
};

/// The tried values (key -> text) that differ from what `definition` has saved.
std::vector<TriedValue> tried_differences(const JsonValue& definition, const std::map<std::string, std::string>& tried);

/// `base` with only the `chosen` keys set to their tried values. nullopt with `err` like edited_definition().
std::optional<JsonValue> with_tried_values(const JsonValue& base, const JsonValue& keys,
                                           const std::map<std::string, std::string>& tried,
                                           const std::set<std::string>& chosen, std::string& err);

/// A `when` object as indented lines ("all", "  area.name eq harbor", ...).
std::vector<std::string> condition_lines(const JsonValue& when);

/// One `stage_report` frame as a line: recipe, steps, skipped, files read, ms.
std::string report_line(const JsonValue& report_frame);

} // namespace ergo::studio::views::situation_model
