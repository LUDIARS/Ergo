#pragma once

// Internal: one column per fact over the rows of a trace. Observations become the facts obs.*.

#include "ergo/situation/observation.h"
#include "ergo/situation/segment.h"
#include "ergo/situation/trace.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ergo::situation::detail {

/// What a card says about an observed fact, and the confidence member that belongs to it.
/// Empty when the card does not say.
FactState observed_value(const Observation& card, const std::string& fact);
std::string confidence_member(const std::string& fact);

/// The value of `fact` at every row. A host fact is taken as recorded. An observed fact skips cards
/// below `min_confidence`, settles values that only go back and forth, is held until the next card
/// and is extended back to the first row.
std::vector<FactState> fact_column(const Trace& trace, const std::vector<Observation>& cards, double min_confidence,
                                   const std::string& fact);

/// A value that differs from two equal neighbours goes back and forth. Each unbroken stretch of
/// such values, with the value at either end, becomes the more frequent one (the earlier on a tie).
void settle_back_and_forth(std::vector<Value>& values);

} // namespace ergo::situation::detail
