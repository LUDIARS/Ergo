#pragma once

/// Drafts - from segments to files a person can take over: one situation per set of values, the
/// condition that says when it holds, the abstract assets it asks for and the facts the game would
/// have to publish where no condition can be written.

#include "ergo/situation/analysis_config.h"
#include "ergo/situation/condition_candidates.h"
#include "ergo/situation/definition.h"
#include "ergo/situation/observation.h"
#include "ergo/situation/segment.h"
#include "ergo/situation/trace.h"
#include "ergo/situation/vocabulary.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace ergo::situation {

/// The most frequent word a member had (the one seen first on a tie), and how often.
struct MemberMode {
    std::string value;        // "" when no card said it
    std::size_t count = 0;    // cards with this value
    std::size_t said  = 0;    // cards that said anything

    double share() const { return said ? static_cast<double>(count) / static_cast<double>(said) : 0.0; }
};

struct CountedWord {
    std::string word;
    std::size_t count = 0;
};

/// What the cards of some segments say together. Members below the confidence limit are left out.
struct CardSummary {
    std::size_t              cards = 0;
    MemberMode               place, time, weather, activity, light_level, light_tone;
    MemberMode               indoor;      // "indoor" / "outdoor"
    MemberMode               tension;     // "0" .. "4"
    std::vector<CountedWord> mood, light_source, sound_sources;   // most frequent first, then by name
    std::vector<CountedWord> subjects;
    std::map<std::string, MemberMode> subject_counts;             // by kind, only where a card counted
    std::vector<std::string> shots;       // in time order
    std::map<std::string, std::vector<std::string>> sound_shots;  // the screens a sound source was seen on

    /// On at least half of the cards: it goes on, rather than coming up now and then.
    bool is_common(const CountedWord& word) const { return word.count * 2 >= cards; }

    /// Mean share of place / time / weather / activity / tension over those that were said (4 decimals).
    double agree() const;
};

struct SituationDraft {
    std::string              id;
    std::string              layer;
    std::vector<std::string> facts;       // the layer's facts ...
    std::vector<FactState>   values;      // ... and the values this situation stands for
    std::vector<std::size_t> segments;    // indices into the layer's segments
    ConditionChoice          condition;
    CardSummary              seen;
    Definition               definition;
    std::vector<std::string> evidence;    // screens, relative to the analysis root
};

/// An abstract asset (schema clio-asset-request-v1).
struct AssetRequest {
    std::string              id;          // "harbor-night/ambience"
    std::string              kind;
    std::string              intent;
    std::vector<std::string> must, want;
    bool                     has_loop    = false;
    bool                     loop        = false;
    int                      min_seconds = 0;   // 0: no limit
    std::vector<std::string> license;
    AssetBind                bind;
    std::vector<std::string> evidence;
};

/// A fact the game does not publish, so a situation cannot be recognized while it runs.
struct MissingFact {
    std::string              observed;    // "obs.time"
    FactState                value;
    std::vector<std::string> situations;
};

struct Drafts {
    std::vector<SituationDraft> situations;   // by layer, then by first appearance
    std::vector<AssetRequest>   assets;       // by id
    std::vector<MissingFact>    missing;      // by observed fact, then by first appearance
};

CardSummary summarize_cards(const std::vector<const Observation*>& cards, double min_confidence);

/// `shot_prefix` is put before a screen's path to make it relative to the analysis root ("run-01/").
Drafts draft_situations(const Trace& trace, const std::vector<Observation>& cards, const Segmentation& segmentation,
                        const Vocabulary& vocabulary, const AnalysisConfig& config, const std::string& shot_prefix);

/// `clio-asset-request-v1`, and the file name for it ('/' becomes "__").
std::string to_json(const AssetRequest& request);
std::string asset_file_name(const std::string& asset_id);

} // namespace ergo::situation
