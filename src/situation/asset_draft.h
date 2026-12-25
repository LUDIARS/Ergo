#pragma once

// Internal: abstract assets from what the cards of a scene say.

#include "ergo/situation/drafts.h"

#include <string>
#include <vector>

namespace ergo::situation::detail {

/// "harbor-night" from the observed place and time; "" when neither was seen.
std::string asset_scope(const CardSummary& seen);

/// The requests of one kind for a scope. `sound.sfx` gives one per word; the others give one or none.
std::vector<AssetRequest> draft_assets(const std::string& scope, const std::string& kind, const CardSummary& seen,
                                       const Vocabulary& vocabulary, const AnalysisConfig& config,
                                       const std::string& shot_prefix);

/// The first, the middle and the last screen, relative to the analysis root.
std::vector<std::string> pick_evidence(const std::vector<std::string>& shots, const std::string& shot_prefix);

} // namespace ergo::situation::detail
