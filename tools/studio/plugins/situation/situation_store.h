#pragma once
/// The situation folder as the plugin edits it: definitions, stage recipes, the asset lock and
/// the shipping pack. Every write is checked first (ergo::situation::check_set) and refused with
/// the findings when it would add an error; every file goes through write_replacing(). The store
/// keeps no state between calls: the files are the truth.
#include "situation_paths.h"

#include "../common/json_util.h"

#include "ergo/situation/load.h"

#include <optional>
#include <string>
#include <vector>

namespace ergo::studio::plugins::situation {

/// The result of one store operation, in the terms the HTTP route answers with.
struct StoreAnswer {
    int                                   status = 200;   ///< 200, or why not (400 / 404 / 409 / 422 / 500)
    std::string                           err;            ///< "" when status is 200
    std::vector<ergo::situation::Finding> findings;       ///< what the check said (refused saves, and warnings)
    std::string                           file;           ///< the file written, relative to the situation dir

    /// True when the operation was done.
    bool ok() const { return status == 200; }
};

class SituationStore {
public:
    /// `roots` must be configured(); the plugin answers "not configured" before it gets here.
    explicit SituationStore(SituationRoots roots);

    /// The folders this store works in.
    const SituationRoots& roots() const { return roots_; }

    /// The whole set, the lock and the findings, read now.
    ergo::situation::LoadResult load() const;

    /// Check, then write situations/<id>.situation.json. `create` refuses an id that exists.
    StoreAnswer save_definition(const JsonValue& definition, bool create);
    /// Remove a definition. Refused while a stage recipe names it.
    StoreAnswer delete_definition(const std::string& id);
    /// Check, then write stages/<id>.stage.json.
    StoreAnswer save_stage(const JsonValue& recipe);
    /// Remove a stage recipe.
    StoreAnswer delete_stage(const std::string& id);
    /// Point `asset` at a file under the asset root, or at a named thing, as resolved by a human.
    StoreAnswer assign(const std::string& asset, const std::string& kind, const std::string& file,
                       const std::string& name);
    /// Write the shipping pack to out/situation.pack.json. Refused while the set has an error.
    StoreAnswer export_pack();
    /// The JSON of a saved recipe (what `live/stage` sends to the game), or nullopt with `err`.
    std::optional<JsonValue> read_stage(const std::string& id, std::string& err) const;

private:
    SituationRoots roots_;
};

} // namespace ergo::studio::plugins::situation
