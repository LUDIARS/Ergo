// Reading the answers someone gave about the boundaries of a segmentation.

#include "ergo/situation/segment.h"

#include "set_parse.h"

#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

constexpr std::size_t kMaxAnswersBytes = 4 * 1024 * 1024;

bool answer_from_string(const std::string& text, BoundaryAnswerKind& out) {
    if (text == "same") out = BoundaryAnswerKind::Same;
    else if (text == "changed") out = BoundaryAnswerKind::Changed;
    else if (text == "unsure") out = BoundaryAnswerKind::Unsure;
    else return false;
    return true;
}

bool decision_from_string(const std::string& text, BoundaryDecision& out) {
    if (text == "keep") out = BoundaryDecision::Keep;
    else if (text == "remove") out = BoundaryDecision::Remove;
    else return false;
    return true;
}

bool read_answer(const jsonm::JsonValue& item, BoundaryAnswer& out) {
    if (!item.is_object()) return false;
    out.id                       = detail::string_member(item, "id");
    const jsonm::JsonValue* pair = item.find("pair");
    if (out.id.empty() || !pair || !pair->is_array() || !pair->a || pair->a->size() != 2) return false;
    out.before_hash                  = (*pair->a)[0].as_string();
    out.after_hash                   = (*pair->a)[1].as_string();
    const jsonm::JsonValue* answer   = item.find("answer");
    const jsonm::JsonValue* decision = item.find("decision");
    if (!answer && !decision) return false;
    if (answer && !answer_from_string(answer->as_string(), out.answer)) return false;
    return !decision || decision_from_string(decision->as_string(), out.decision);
}

} // namespace

bool parse_boundary_answers(std::string_view json, std::vector<BoundaryAnswer>& out, std::vector<Finding>& findings) {
    out.clear();
    const auto report = [&findings](const std::string& where, std::string message) {
        findings.push_back(detail::make_finding(Severity::Error, "ANS-C03", "", where, std::move(message)));
    };
    jsonm::JsonValue root;
    if (!detail::parse_object(json, kMaxAnswersBytes, root) ||
        detail::string_member(root, "schema") != "ergo-situation-boundary-answers-v1") {
        report("answers", "not a JSON object with the schema ergo-situation-boundary-answers-v1");
        return false;
    }
    const jsonm::JsonValue* answers = root.find("answers");
    if (!answers || !answers->is_array() || !answers->a) {
        report("answers", "answers must be a list");
        return false;
    }
    for (std::size_t i = 0; i < answers->a->size(); ++i) {
        BoundaryAnswer answer;
        if (read_answer((*answers->a)[i], answer)) {
            out.push_back(std::move(answer));
        } else {
            report("answers[" + std::to_string(i) + "]",
                   "needs id, pair (two hashes) and answer (same / changed / unsure) or decision (keep / remove)");
        }
    }
    return true;
}

} // namespace ergo::situation
