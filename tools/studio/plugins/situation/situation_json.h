#pragma once
/// The JSON the situation plugin's read routes answer with, built from what
/// ergo::situation::load_set_from_dir() returned.
#include "../common/json_util.h"

#include "ergo/situation/load.h"

#include <string>
#include <vector>

namespace ergo::studio::plugins::situation {

/// One finding as {severity, code, situation, path, message}.
JsonValue finding_json(const ergo::situation::Finding& finding);
/// A list of findings.
JsonValue findings_json(const std::vector<ergo::situation::Finding>& findings);

/// `GET set`: layers, keys, facts and one summary row per definition (counts of its errors,
/// warnings, unresolved needs and stage recipes).
JsonValue set_json(const ergo::situation::LoadResult& loaded);
/// `GET situation`: the definition as it is on disk, its findings, its stage recipes and its
/// needs with their state in the asset lock. A null value when `id` is unknown.
JsonValue definition_json(const ergo::situation::LoadResult& loaded, const std::string& id);
/// `GET stages`: every stage recipe with its JSON.
JsonValue stages_json(const ergo::situation::Set& set);
/// `GET lock`: the entries of the asset lock.
JsonValue lock_json(const ergo::situation::AssetLock& lock);

} // namespace ergo::studio::plugins::situation
