#include "analysis_report.h"

#include "json_text.h"
#include "json_util.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ergo::situation::detail {

namespace {

jsonm::JsonValue text(std::string value) { return jsonm::JsonValue::make_string(std::move(value)); }
jsonm::JsonValue count(std::uint64_t value) { return jsonm::JsonValue::make_number(static_cast<double>(value)); }
jsonm::JsonValue ratio(double value) { return jsonm::JsonValue::make_number(std::round(value * 10000.0) / 10000.0); }

jsonm::JsonValue document(const char* schema) {
    auto root = jsonm::JsonValue::make_object();
    root.set("schema", text(schema));
    return root;
}

/// null for a fact that does not exist (or was not observed).
jsonm::JsonValue state_json(const FactState& state) {
    return state ? value_to_json(*state) : jsonm::JsonValue::make_null();
}

jsonm::JsonValue values_json(const std::vector<std::string>& facts, const std::vector<FactState>& values) {
    auto out = jsonm::JsonValue::make_object();
    for (std::size_t i = 0; i < facts.size(); ++i) out.set(facts[i], state_json(values[i]));
    return out;
}

jsonm::JsonValue findings_json(const std::vector<Finding>& findings) {
    auto out = jsonm::JsonValue::make_array();
    for (const Finding& finding : findings) {
        auto item = jsonm::JsonValue::make_object();
        item.set("code", text(finding.code));
        item.set("where", text(finding.path));
        item.set("message", text(finding.message));
        out.push(std::move(item));
    }
    return out;
}

const LayerSegments& layer_of(const SituationDraft& draft, const Segmentation& segmentation) {
    return *std::find_if(segmentation.layers.begin(), segmentation.layers.end(),
                         [&draft](const LayerSegments& layer) { return layer.layer == draft.layer; });
}

jsonm::JsonValue times_json(const SituationDraft& draft, const Segmentation& segmentation) {
    const LayerSegments& layer = layer_of(draft, segmentation);
    auto                 out   = jsonm::JsonValue::make_array();
    for (const std::size_t index : draft.segments) {
        auto item = jsonm::JsonValue::make_object();
        item.set("t0", count(layer.segments[index].t0));
        item.set("t1", count(layer.segments[index].t1));
        out.push(std::move(item));
    }
    return out;
}

jsonm::JsonValue fit_json(std::uint64_t hit, std::uint64_t total, double share) {
    auto out = jsonm::JsonValue::make_object();
    out.set("hit", count(hit));
    out.set("total", count(total));
    out.set("ratio", total ? ratio(share) : jsonm::JsonValue::make_null());
    return out;
}

jsonm::JsonValue candidate_json(const ConditionCandidate& candidate) {
    auto out = jsonm::JsonValue::make_object();
    out.set("method", text(to_string(candidate.method)));
    out.set("when", condition_to_json(candidate.when));
    out.set("inside", fit_json(candidate.fit.inside_hit, candidate.fit.inside_total, candidate.fit.inside()));
    out.set("outside", fit_json(candidate.fit.outside_hit, candidate.fit.outside_total, candidate.fit.outside()));
    out.set("provisional", jsonm::JsonValue::make_bool(candidate.provisional));
    out.set("accepted", jsonm::JsonValue::make_bool(candidate.accepted));
    return out;
}

jsonm::JsonValue shot_json(const BoundaryShot& shot) {
    auto out = jsonm::JsonValue::make_object();
    out.set("t", count(shot.t));
    out.set("file", text(shot.shot.file));
    out.set("hash", text(shot.shot.hash));
    return out;
}

const char* answer_name(BoundaryAnswerKind answer) {
    switch (answer) {
        case BoundaryAnswerKind::Same:    return "same";
        case BoundaryAnswerKind::Changed: return "changed";
        case BoundaryAnswerKind::Unsure:  return "unsure";
        case BoundaryAnswerKind::None:    break;
    }
    return "";
}

jsonm::JsonValue boundary_json(const Boundary& boundary) {
    auto out = jsonm::JsonValue::make_object();
    out.set("id", text(boundary.id));
    out.set("layer", text(boundary.layer));
    out.set("t", count(boundary.t));
    if (boundary.has_pair) {
        out.set("before", shot_json(boundary.before));
        out.set("after", shot_json(boundary.after));
    }
    auto changed = jsonm::JsonValue::make_array();
    for (const FactChange& change : boundary.changed) {
        auto item = jsonm::JsonValue::make_object();
        item.set("fact", text(change.fact));
        item.set("from", state_json(change.from));
        item.set("to", state_json(change.to));
        changed.push(std::move(item));
    }
    out.set("changed", std::move(changed));
    if (boundary.answer != BoundaryAnswerKind::None) out.set("answer", text(answer_name(boundary.answer)));
    if (boundary.answer == BoundaryAnswerKind::Same) out.set("mark", text("same"));
    if (boundary.decision != BoundaryDecision::None) {
        out.set("decision", text(boundary.decision == BoundaryDecision::Keep ? "keep" : "remove"));
    }
    out.set("state", text(boundary.removed ? "removed" : boundary.to_confirm() ? "to_confirm" : "kept"));
    return out;
}

/// The candidate that came closest to telling the segments apart.
const ConditionCandidate* nearest(const ConditionChoice& choice) {
    const ConditionCandidate* best = nullptr;
    for (const ConditionCandidate& candidate : choice.candidates) {
        const double margin = candidate.fit.inside() - candidate.fit.outside();
        if (!best || margin > best->fit.inside() - best->fit.outside()) best = &candidate;
    }
    return best;
}

/// Observations below the confidence limit: not used, and worth a person's look.
jsonm::JsonValue unsure_json(const std::vector<Observation>& cards, double limit) {
    auto out = jsonm::JsonValue::make_array();
    for (const Observation& card : cards) {
        for (const auto& [member, confidence] : card.confidence) {
            if (confidence >= limit) continue;
            auto item = jsonm::JsonValue::make_object();
            item.set("t", count(card.t));
            item.set("shot", text(card.shot));
            item.set("member", text(member));
            item.set("confidence", jsonm::JsonValue::make_number(confidence));
            out.push(std::move(item));
        }
    }
    return out;
}

/// Where a card had to say "other", with its note: candidates for new words.
jsonm::JsonValue others_json(const std::vector<Observation>& cards) {
    auto out = jsonm::JsonValue::make_array();
    for (const Observation& card : cards) {
        const auto note = [&](const char* member, const std::string& word) {
            if (word != kOtherTag) return;
            auto item = jsonm::JsonValue::make_object();
            item.set("t", count(card.t));
            item.set("member", text(member));
            item.set("note", text(card.note));
            out.push(std::move(item));
        };
        note("place", card.place);
        note("time", card.time);
        note("weather", card.weather);
        note("activity", card.activity);
        note("light.level", card.light_level);
        note("light.tone", card.light_tone);
        for (const std::string& word : card.light_source) note("light.source", word);
        for (const ObservedSubject& subject : card.subjects) note("subjects", subject.kind);
        for (const std::string& word : card.mood) note("mood", word);
        for (const std::string& word : card.sound_sources) note("sound_sources", word);
    }
    return out;
}

} // namespace

std::string observations_report(const ObservationSet& observations, const AnalysisConfig& config) {
    auto root = document("ergo-situation-observation-report-v1");
    root.set("accepted", count(observations.cards.size()));
    auto rejected = jsonm::JsonValue::make_array();
    for (const RejectedCard& card : observations.rejected) {
        auto item = jsonm::JsonValue::make_object();
        item.set("line", count(card.line));
        item.set("reasons", findings_json(card.reasons));
        rejected.push(std::move(item));
    }
    root.set("rejected", std::move(rejected));
    root.set("warnings", findings_json(observations.warnings));
    root.set("unsure", unsure_json(observations.cards, config.confidence));
    root.set("other", others_json(observations.cards));
    return json_pretty(root);
}

std::string segments_report(const Segmentation& segmentation, const Drafts& drafts) {
    auto root   = document("ergo-situation-segments-v1");
    auto layers = jsonm::JsonValue::make_array();
    for (const LayerSegments& layer : segmentation.layers) {
        auto list = jsonm::JsonValue::make_array();
        for (std::size_t i = 0; i < layer.segments.size(); ++i) {
            const Segment& segment = layer.segments[i];
            auto           item    = jsonm::JsonValue::make_object();
            item.set("t0", count(segment.t0));
            item.set("t1", count(segment.t1));
            item.set("values", values_json(layer.facts, segment.values));
            for (const SituationDraft& draft : drafts.situations) {
                if (draft.layer != layer.layer) continue;
                if (std::find(draft.segments.begin(), draft.segments.end(), i) == draft.segments.end()) continue;
                item.set("situation", text(draft.id));
                auto assets = jsonm::JsonValue::make_array();
                for (const Need& need : draft.definition.needs) assets.push(text(need.asset));
                item.set("assets", std::move(assets));
            }
            list.push(std::move(item));
        }
        auto entry = jsonm::JsonValue::make_object();
        entry.set("layer", text(layer.layer));
        entry.set("absorbed_short", count(layer.absorbed));
        entry.set("segments", std::move(list));
        layers.push(std::move(entry));
    }
    root.set("layers", std::move(layers));
    return json_pretty(root);
}

std::string boundaries_report(const Segmentation& segmentation) {
    auto root = document("ergo-situation-boundaries-v1");
    root.set("to_confirm", count(segmentation.to_confirm()));
    auto list = jsonm::JsonValue::make_array();
    for (const Boundary& boundary : segmentation.boundaries) list.push(boundary_json(boundary));
    root.set("boundaries", std::move(list));
    return json_pretty(root);
}

std::string conditions_report(const Drafts& drafts, const Set& existing) {
    auto root = document("ergo-situation-conditions-v1");
    auto list = jsonm::JsonValue::make_array();
    for (const SituationDraft& draft : drafts.situations) {
        auto item = jsonm::JsonValue::make_object();
        item.set("situation", text(draft.id));
        item.set("layer", text(draft.layer));
        item.set("exists", jsonm::JsonValue::make_bool(existing.find_definition(draft.id) != nullptr));
        const ConditionCandidate* choice = draft.condition.choice();
        item.set("chosen", choice ? text(to_string(choice->method)) : jsonm::JsonValue::make_null());
        item.set("provisional", jsonm::JsonValue::make_bool(choice && choice->provisional));
        auto candidates = jsonm::JsonValue::make_array();
        for (const ConditionCandidate& candidate : draft.condition.candidates) {
            candidates.push(candidate_json(candidate));
        }
        item.set("candidates", std::move(candidates));
        list.push(std::move(item));
    }
    root.set("situations", std::move(list));
    return json_pretty(root);
}

std::string missing_facts_report(const Drafts& drafts, const Segmentation& segmentation) {
    auto root = document("ergo-situation-missing-facts-v1");
    auto list = jsonm::JsonValue::make_array();
    for (const MissingFact& missing : drafts.missing) {
        auto item = jsonm::JsonValue::make_object();
        item.set("observed", text(missing.observed));
        item.set("value", state_json(missing.value));
        auto situations = jsonm::JsonValue::make_array();
        for (const SituationDraft& draft : drafts.situations) {
            if (std::find(missing.situations.begin(), missing.situations.end(), draft.id) == missing.situations.end()) {
                continue;
            }
            auto entry = jsonm::JsonValue::make_object();
            entry.set("situation", text(draft.id));
            entry.set("segments", times_json(draft, segmentation));
            const ConditionCandidate* best = nearest(draft.condition);
            entry.set("nearest", best ? candidate_json(*best) : jsonm::JsonValue::make_null());
            situations.push(std::move(entry));
        }
        item.set("needed_for", std::move(situations));
        list.push(std::move(item));
    }
    root.set("facts", std::move(list));
    return json_pretty(root);
}

std::string work_file(const SituationDraft& draft, const Segmentation& segmentation) {
    auto root = document("ergo-situation-work-v1");
    root.set("id", text(draft.id));
    root.set("state", text("draft"));
    root.set("values", values_json(draft.facts, draft.values));
    root.set("segments", times_json(draft, segmentation));
    auto evidence = jsonm::JsonValue::make_array();
    for (const std::string& shot : draft.evidence) evidence.push(text(shot));
    root.set("evidence", std::move(evidence));
    const ConditionCandidate* choice = draft.condition.choice();
    root.set("condition", choice ? candidate_json(*choice) : jsonm::JsonValue::make_null());
    const std::pair<const char*, const MemberMode*> members[] = {
        {"place", &draft.seen.place},       {"time", &draft.seen.time},       {"weather", &draft.seen.weather},
        {"activity", &draft.seen.activity}, {"tension", &draft.seen.tension}, {"indoor", &draft.seen.indoor}};
    auto agree = jsonm::JsonValue::make_object();
    for (const auto& [name, member] : members) {
        if (member->said) agree.set(name, fit_json(member->count, member->said, member->share()));
    }
    root.set("agree", std::move(agree));
    return json_pretty(root);
}

} // namespace ergo::situation::detail
