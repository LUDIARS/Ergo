// One analysis, from what was read to the files of the result. No file is touched here.

#include "ergo/situation/analysis.h"

#include "analysis_report.h"
#include "ergo/situation/check.h"
#include "ergo/situation/load.h"
#include "json_text.h"
#include "set_parse.h"

#include <algorithm>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

/// "run-01/trace.jsonl" -> "run-01/".
std::string folder_of(const std::string& path) {
    const std::size_t slash = path.rfind('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash + 1);
}

std::string pretty_definition(const Definition& def) {
    jsonm::JsonValue root;
    const std::string line = to_json(def);
    if (!detail::parse_object(line, kMaxSetFileBytes, root)) return line + "\n";
    return detail::json_pretty(root);
}

/// The drafts together with the layers, keys and facts of the set they are meant for.
std::vector<Finding> check_drafts(const Set& set, const Drafts& drafts) {
    Set probe;
    probe.unit       = set.unit;
    probe.layers     = set.layers;
    probe.enter_hold = set.enter_hold;
    probe.exit_hold  = set.exit_hold;
    probe.keys       = set.keys;
    probe.facts      = set.facts;
    for (const SituationDraft& draft : drafts.situations) probe.definitions.push_back(draft.definition);
    return check_set(probe);
}

} // namespace

AnalysisResult analyze(const AnalysisInput& input) {
    AnalysisResult       out;
    const ObservationSet observations = parse_observations(input.cards, input.vocabulary, input.trace);
    const Segmentation   segmentation =
        segment_trace(input.trace, observations.cards, input.config, input.answers);
    const Drafts drafts = draft_situations(input.trace, observations.cards, segmentation, input.vocabulary,
                                           input.config, folder_of(input.config.trace));

    out.findings = segmentation.findings;
    for (const LayerRule& rule : input.config.layers) {
        if (input.set.layer_index(rule.layer) >= 0) continue;
        out.findings.push_back(detail::make_finding(Severity::Error, "CFG-C01", "", "layers",
                                                    "the situation set has no layer '" + rule.layer + "'"));
    }
    const std::vector<Finding> checks = check_drafts(input.set, drafts);
    out.findings.insert(out.findings.end(), checks.begin(), checks.end());

    const auto add = [&out](std::string path, std::string text) {
        out.files.push_back({std::move(path), std::move(text)});
    };
    add("analysis/observations.json", detail::observations_report(observations, input.config));
    add("analysis/segments.json", detail::segments_report(segmentation, drafts));
    add("analysis/boundaries.json", detail::boundaries_report(segmentation));
    add("analysis/conditions.json", detail::conditions_report(drafts, input.set));
    add("analysis/missing_facts.json", detail::missing_facts_report(drafts, segmentation));
    for (const SituationDraft& draft : drafts.situations) {
        add("situations/" + draft.id + ".situation.json", pretty_definition(draft.definition));
        add("work/" + draft.id + ".json", detail::work_file(draft, segmentation));
    }
    for (const AssetRequest& asset : drafts.assets) {
        add("situations/assets/" + asset_file_name(asset.id), to_json(asset));
    }
    std::sort(out.files.begin(), out.files.end(),
              [](const AnalysisFile& a, const AnalysisFile& b) { return a.path < b.path; });

    AnalysisCounts& counts = out.counts;
    counts.cards_accepted  = observations.cards.size();
    counts.cards_rejected  = observations.rejected.size();
    for (const LayerSegments& layer : segmentation.layers) counts.segments += layer.segments.size();
    counts.boundaries = static_cast<std::size_t>(
        std::count_if(segmentation.boundaries.begin(), segmentation.boundaries.end(),
                      [](const Boundary& boundary) { return !boundary.removed; }));
    counts.to_confirm  = segmentation.to_confirm();
    counts.situations  = drafts.situations.size();
    counts.provisional = static_cast<std::size_t>(
        std::count_if(drafts.situations.begin(), drafts.situations.end(), [](const SituationDraft& draft) {
            return draft.condition.choice() && draft.condition.choice()->provisional;
        }));
    counts.missing_facts = drafts.missing.size();
    counts.assets        = drafts.assets.size();
    return out;
}

} // namespace ergo::situation
