#pragma once

// Internal: the JSON files that explain an analysis.

#include "ergo/situation/analysis.h"

#include <string>

namespace ergo::situation::detail {

std::string observations_report(const ObservationSet& observations, const AnalysisConfig& config);
std::string segments_report(const Segmentation& segmentation, const Drafts& drafts);
std::string boundaries_report(const Segmentation& segmentation);
std::string conditions_report(const Drafts& drafts, const Set& existing);
std::string missing_facts_report(const Drafts& drafts, const Segmentation& segmentation);
std::string work_file(const SituationDraft& draft, const Segmentation& segmentation);

} // namespace ergo::situation::detail
