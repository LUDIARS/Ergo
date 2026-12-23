#pragma once

/// Which facts of the running game say "we are in this situation": proposals for `when`, measured
/// on the trace they were made from.

#include "ergo/situation/analysis_config.h"
#include "ergo/situation/condition.h"
#include "ergo/situation/segment.h"
#include "ergo/situation/trace.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace ergo::situation {

/// How a condition fits: the time it is True inside and outside the segments (Unknown is not True).
struct ConditionFit {
    std::uint64_t inside_hit    = 0;
    std::uint64_t inside_total  = 0;
    std::uint64_t outside_hit   = 0;
    std::uint64_t outside_total = 0;

    double inside() const { return inside_total ? static_cast<double>(inside_hit) / static_cast<double>(inside_total) : 0.0; }
    /// 0 when the trace has nothing outside.
    double outside() const { return outside_total ? static_cast<double>(outside_hit) / static_cast<double>(outside_total) : 0.0; }
};

enum class ConditionMethod : std::uint8_t {
    Facts,      // every fact that helps to tell the segments apart
    FactsMin,   // the same with the facts removed that change nothing outside
    Marker,     // a range of a host mark: stops fitting when the order of the game changes
};
const char* to_string(ConditionMethod method);

struct ConditionCandidate {
    ConditionMethod method = ConditionMethod::Facts;
    Condition       when;
    ConditionFit    fit;
    bool            provisional = false;   // always true for Marker
    bool            accepted    = false;   // fits as the settings ask
};

struct ConditionChoice {
    std::vector<ConditionCandidate> candidates;
    std::ptrdiff_t                  chosen = -1;   // -1: neither facts nor marks can say it

    const ConditionCandidate* choice() const {
        return chosen < 0 ? nullptr : &candidates[static_cast<std::size_t>(chosen)];
    }
};

/// Propose conditions for the given segments of one layer (indices into `layer.segments`). Marks are
/// only tried when facts are not enough.
ConditionChoice propose_condition(const Trace& trace, const LayerSegments& layer,
                                  const std::vector<std::size_t>& segments, const LayerRule& rule,
                                  const AnalysisConfig& config);

} // namespace ergo::situation
