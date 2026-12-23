#pragma once

/// Observation - what someone (or some model) saw on one screen, as a card with fixed members and
/// words from the vocabulary (schema ergo-situation-observation-v1, one JSON object per line).
///
/// The cards arrive as a file. Asking a model is not part of this library: whatever wrote them, the
/// same cards always give the same result.
///
/// | code    | severity | what                                                                       |
/// |---------|----------|----------------------------------------------------------------------------|
/// | OBS-C01 | error    | not a JSON object, wrong schema                                            |
/// | OBS-C02 | error    | a value that is not in the vocabulary                                      |
/// | OBS-C03 | error    | a member of the wrong type                                                 |
/// | OBS-C04 | error    | a number out of range, more entries than allowed                           |
/// | OBS-C05 | error    | a required member is missing                                               |
/// | OBS-C06 | error    | does not match the trace (t, shot, shot_hash), or a path that leaves it    |
/// | OBS-C07 | error    | a second card for the same moment                                          |
/// | OBS-W01 | warning  | a member this version does not know                                        |
/// | OBS-W02 | warning  | no shot_hash, so a replaced screen would not be noticed                    |

#include "ergo/situation/finding.h"
#include "ergo/situation/trace.h"
#include "ergo/situation/vocabulary.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

constexpr std::size_t kMaxCardLineBytes  = 64 * 1024;
constexpr std::size_t kMaxCardsBytes     = 64 * 1024 * 1024;
constexpr std::size_t kMaxCardMoods      = 3;
constexpr std::size_t kMaxCardListItems  = 16;
constexpr int         kMaxTension        = 4;

struct ObservedSubject {
    std::string kind;
    int         count = 0;   // 0: not said
};

struct Observation {
    std::uint64_t t = 0;
    std::string   shot;
    std::string   shot_hash;
    std::string   observer_kind, observer_model, observer_prompt;

    // "" / false in has_* : the card does not say.
    std::string                  place, time, weather, activity;
    bool                         has_indoor = false;
    bool                         indoor     = false;
    std::string                  light_level, light_tone;
    std::vector<std::string>     light_source;
    std::vector<ObservedSubject> subjects;
    bool                         has_tension = false;
    int                          tension     = 0;
    std::vector<std::string>     mood;
    std::vector<std::string>     sound_sources;
    std::map<std::string, bool>  ui;
    std::map<std::string, double> confidence;
    std::string                  note;

    /// The stated confidence of a member ("place", "light" ...), 1 when the card states none.
    double confidence_of(const std::string& member) const;
};

/// A card that was not taken, with every member that was wrong.
struct RejectedCard {
    std::size_t          line = 0;      // 1-based line in the file
    std::vector<Finding> reasons;       // `path` is the member ("place.value")
};

struct ObservationSet {
    std::vector<Observation>  cards;     // accepted, in the order of `t`, at most one per moment
    std::vector<RejectedCard> rejected;
    std::vector<Finding>      warnings;
};

/// Read and check every line. A card with one bad member is not taken at all.
ObservationSet parse_observations(std::string_view jsonl, const Vocabulary& vocabulary, const Trace& trace);

} // namespace ergo::situation
