#pragma once

// Internal: the id and the definition of one drafted situation.

#include "ergo/situation/drafts.h"

#include <string>
#include <vector>

namespace ergo::situation::detail {

/// The id a set of layer values gives ("harbor-night", "tension-3"); "" when no value has usable letters.
std::string id_from_values(const std::vector<std::string>& facts, const std::vector<FactState>& values);

/// describe / when / needs / layer / priority from the draft's cards, condition and assets.
Definition draft_definition(const SituationDraft& draft, const std::vector<Need>& needs,
                            const Vocabulary& vocabulary, const AnalysisConfig& config);

} // namespace ergo::situation::detail
