// Grouping segments into situations and putting their drafts together.

#include "ergo/situation/drafts.h"

#include "asset_draft.h"
#include "definition_draft.h"

#include <algorithm>
#include <set>
#include <utility>

namespace ergo::situation {

namespace {

bool is_idle(const LayerRule& rule, const Segment& segment) {
    for (std::size_t i = 0; i < rule.facts.size(); ++i) {
        if (!segment.values[i]) continue;
        const Value& value  = *segment.values[i];
        const auto   listed = rule.idle.find(rule.facts[i]);
        const bool   idle   = listed != rule.idle.end()
                                  ? std::find(listed->second.begin(), listed->second.end(), value) != listed->second.end()
                                  : value == Value::text("none") || value == Value::boolean(false);
        if (!idle) return false;
    }
    return true;
}

/// Segments of one layer with the same values are one situation, however often it comes back.
std::vector<SituationDraft> group_segments(const LayerRule& rule, const LayerSegments& layer) {
    std::vector<SituationDraft> out;
    for (std::size_t i = 0; i < layer.segments.size(); ++i) {
        const Segment& segment = layer.segments[i];
        if (is_idle(rule, segment)) continue;
        const auto it = std::find_if(out.begin(), out.end(), [&segment](const SituationDraft& draft) {
            return draft.values == segment.values;
        });
        if (it != out.end()) {
            it->segments.push_back(i);
            continue;
        }
        SituationDraft draft;
        draft.layer    = layer.layer;
        draft.facts    = layer.facts;
        draft.values   = segment.values;
        draft.segments = {i};
        out.push_back(std::move(draft));
    }
    return out;
}

std::string unique_id(std::string wanted, const std::string& layer, std::set<std::string>& taken) {
    if (wanted.empty()) wanted = layer.substr(0, 60);
    std::string id = wanted;
    for (int n = 2; !taken.insert(id).second; ++n) id = wanted + "-" + std::to_string(n);
    return id;
}

/// The cards whose moment lies in the draft's segments, in time order.
std::vector<const Observation*> cards_of(const SituationDraft& draft, const LayerSegments& layer,
                                         const std::vector<Observation>& cards) {
    std::vector<const Observation*> out;
    for (const Observation& card : cards) {
        const bool inside = std::any_of(draft.segments.begin(), draft.segments.end(), [&](std::size_t index) {
            return card.t >= layer.segments[index].t0 && card.t < layer.segments[index].t1;
        });
        if (inside) out.push_back(&card);
    }
    return out;
}

std::string need_id(const AssetRequest& request) {
    if (request.kind == "sound.ambience") return "amb";
    return request.id.substr(request.id.rfind('/') + 1);
}

/// Collects who wants which kind of asset for which scene, so that a scene gets one request however
/// many situations ask for it.
class AssetPlan {
public:
    void want(const std::string& scope, const std::string& kind, const std::vector<const Observation*>& cards) {
        std::map<std::uint64_t, const Observation*>& all = cards_[{scope, kind}];
        for (const Observation* card : cards) all.emplace(card->t, card);
    }

    void draft(const Vocabulary& vocabulary, const AnalysisConfig& config, const std::string& shot_prefix) {
        for (const auto& [key, by_time] : cards_) {
            std::vector<const Observation*> cards;
            for (const auto& item : by_time) cards.push_back(item.second);
            const CardSummary seen = summarize_cards(cards, config.confidence);
            requests_[key] = detail::draft_assets(key.first, key.second, seen, vocabulary, config, shot_prefix);
        }
    }

    void add_needs(const std::string& scope, const std::string& kind, std::vector<Need>& needs) const {
        const auto it = requests_.find({scope, kind});
        if (it == requests_.end()) return;
        for (const AssetRequest& request : it->second) {
            if (needs.size() < kMaxNeeds) needs.push_back({need_id(request), "asset:" + request.id, request.kind});
        }
    }

    std::vector<AssetRequest> all() const {
        std::vector<AssetRequest> out;
        for (const auto& item : requests_) out.insert(out.end(), item.second.begin(), item.second.end());
        std::sort(out.begin(), out.end(), [](const AssetRequest& a, const AssetRequest& b) { return a.id < b.id; });
        return out;
    }

private:
    using Key = std::pair<std::string, std::string>;   // scope, kind
    std::map<Key, std::map<std::uint64_t, const Observation*>> cards_;
    std::map<Key, std::vector<AssetRequest>>                   requests_;
};

/// The facts whose value sets this draft apart from the rest of its layer.
std::vector<std::size_t> telling_facts(const SituationDraft& draft, const LayerSegments& layer) {
    std::vector<std::size_t> observed, apart;
    for (std::size_t i = 0; i < draft.facts.size(); ++i) {
        if (!draft.values[i] || !is_reserved_fact_name(draft.facts[i])) continue;
        observed.push_back(i);
        const bool differs = std::any_of(layer.segments.begin(), layer.segments.end(), [&](const Segment& segment) {
            return segment.values[i] != draft.values[i];
        });
        if (differs) apart.push_back(i);
    }
    return apart.empty() ? observed : apart;
}

void note_missing(const SituationDraft& draft, const LayerSegments& layer, std::vector<MissingFact>& missing) {
    for (const std::size_t i : telling_facts(draft, layer)) {
        const auto it = std::find_if(missing.begin(), missing.end(), [&](const MissingFact& item) {
            return item.observed == draft.facts[i] && item.value == draft.values[i];
        });
        if (it != missing.end()) it->situations.push_back(draft.id);
        else missing.push_back({draft.facts[i], draft.values[i], {draft.id}});
    }
}

} // namespace

Drafts draft_situations(const Trace& trace, const std::vector<Observation>& cards, const Segmentation& segmentation,
                        const Vocabulary& vocabulary, const AnalysisConfig& config, const std::string& shot_prefix) {
    Drafts                   out;
    AssetPlan                assets;
    std::set<std::string>    ids;
    std::vector<std::string> scopes;   // per draft
    for (std::size_t l = 0; l < segmentation.layers.size(); ++l) {
        const LayerSegments& layer = segmentation.layers[l];
        const LayerRule&     rule  = config.layers[l];
        for (SituationDraft& draft : group_segments(rule, layer)) {
            draft.id        = unique_id(detail::id_from_values(draft.facts, draft.values), draft.layer, ids);
            draft.condition = propose_condition(trace, layer, draft.segments, rule, config);
            const std::vector<const Observation*> seen = cards_of(draft, layer, cards);
            draft.seen     = summarize_cards(seen, config.confidence);
            draft.evidence = detail::pick_evidence(draft.seen.shots, shot_prefix);
            if (!draft.condition.choice()) note_missing(draft, layer, out.missing);
            std::string scope = detail::asset_scope(draft.seen);
            if (scope.empty()) scope = draft.id;
            for (const std::string& kind : rule.assets) assets.want(scope, kind, seen);
            scopes.push_back(std::move(scope));
            out.situations.push_back(std::move(draft));
        }
    }
    assets.draft(vocabulary, config, shot_prefix);
    for (std::size_t i = 0; i < out.situations.size(); ++i) {
        SituationDraft& draft = out.situations[i];
        const auto      rule  = std::find_if(config.layers.begin(), config.layers.end(),
                                             [&draft](const LayerRule& item) { return item.layer == draft.layer; });
        std::vector<Need> needs;
        for (const std::string& kind : rule->assets) assets.add_needs(scopes[i], kind, needs);
        draft.definition = detail::draft_definition(draft, needs, vocabulary, config);
    }
    out.assets = assets.all();
    std::stable_sort(out.missing.begin(), out.missing.end(),
                     [](const MissingFact& a, const MissingFact& b) { return a.observed < b.observed; });
    return out;
}

} // namespace ergo::situation
