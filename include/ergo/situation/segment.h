#pragma once

/// Cutting a trace into segments, layer by layer, by fixed rules: observations and host facts are
/// lined up as columns over the rows of the trace, and a layer is cut where its set of values
/// changes. The same trace, cards and answers always give the same segments.

#include "ergo/situation/analysis_config.h"
#include "ergo/situation/finding.h"
#include "ergo/situation/observation.h"
#include "ergo/situation/trace.h"
#include "ergo/situation/value.h"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

/// A fact at one row; empty when the fact does not exist there (or nothing was observed).
using FactState = std::optional<Value>;

/// Rows [row_begin, row_end) of the trace, times [t0, t1).
struct Segment {
    std::size_t            row_begin = 0;
    std::size_t            row_end   = 0;
    std::uint64_t          t0        = 0;
    std::uint64_t          t1        = 0;
    std::vector<FactState> values;       // one per fact of the layer

    std::uint64_t length() const { return t1 - t0; }
};

struct LayerSegments {
    std::string              layer;
    std::vector<std::string> facts;
    std::vector<Segment>     segments;   // cover the whole trace, in order
    std::size_t              absorbed = 0;   // short segments that went into a neighbour
};

struct BoundaryShot {
    std::uint64_t t = 0;
    ShotRef       shot;
};

struct FactChange {
    std::string fact;
    FactState   from, to;
};

enum class BoundaryAnswerKind : std::uint8_t { None, Same, Changed, Unsure };
enum class BoundaryDecision : std::uint8_t { None, Keep, Remove };

struct Boundary {
    std::string             id;          // "<layer>@<t>"
    std::string             layer;
    std::uint64_t           t = 0;
    bool                    has_pair = false;   // false: one side has no screen, so nobody can be asked
    BoundaryShot            before, after;
    std::vector<FactChange> changed;
    BoundaryAnswerKind      answer   = BoundaryAnswerKind::None;
    BoundaryDecision        decision = BoundaryDecision::None;
    bool                    removed  = false;   // no longer a boundary: a person decided so

    /// Still to be shown to someone: it has two screens and nobody answered or decided.
    bool to_confirm() const {
        return has_pair && !removed && answer == BoundaryAnswerKind::None && decision == BoundaryDecision::None;
    }
};

/// One answer about a boundary. `same` only marks the boundary; removing it is a person's decision.
struct BoundaryAnswer {
    std::string        id;
    std::string        before_hash, after_hash;   // the two screens the answer is about
    BoundaryAnswerKind answer   = BoundaryAnswerKind::None;
    BoundaryDecision   decision = BoundaryDecision::None;
};

/// Read an answers file (schema ergo-situation-boundary-answers-v1). False when the file cannot be
/// used at all; a single bad entry is skipped with a finding.
///
/// | code    | severity | what                                                      |
/// |---------|----------|-----------------------------------------------------------|
/// | ANS-C01 | warning  | no boundary has this id                                   |
/// | ANS-C02 | warning  | the answer is about other screens than the boundary's     |
/// | ANS-C03 | error    | the file or an entry has the wrong shape                  |
/// | ANS-C04 | warning  | a second answer for the same boundary (the first is used) |
bool parse_boundary_answers(std::string_view json, std::vector<BoundaryAnswer>& out, std::vector<Finding>& findings);

struct Segmentation {
    std::vector<LayerSegments> layers;       // in the order of the settings
    std::vector<Boundary>      boundaries;   // by layer, then by time; removed ones stay listed
    std::vector<Finding>       findings;     // about the answers

    std::size_t to_confirm() const;
};

Segmentation segment_trace(const Trace& trace, const std::vector<Observation>& cards, const AnalysisConfig& config,
                           const std::vector<BoundaryAnswer>& answers = {});

} // namespace ergo::situation
