#include "definition_draft.h"

#include "draft_text.h"
#include "json_text.h"

#include <algorithm>
#include <utility>

namespace ergo::situation::detail {

namespace {

namespace jsonm = ::ergo::common::jsonm;

/// "obs.light.level" -> "level".
std::string last_word(const std::string& fact) {
    const std::size_t dot = fact.rfind('.');
    return dot == std::string::npos ? fact : fact.substr(dot + 1);
}

std::string value_words(const std::string& fact, const Value& value, const Vocabulary& vocabulary) {
    if (fact == "obs.indoor") return value.b ? "屋内" : "屋外";
    if (fact == "obs.tension") return "緊張 " + number_text(value.n);
    if (value.is_string()) return vocabulary.label(value.s);
    if (value.is_number()) return last_word(fact) + " " + number_text(value.n);
    return value.b ? last_word(fact) : last_word(fact) + " なし";
}

void append(std::string& list, const std::string& item) {
    if (item.empty()) return;
    if (!list.empty()) list += "、";
    list += item;
}

/// The phrase that names the situation. A layer cut by place or time is named by its scene.
std::string head_words(const SituationDraft& draft, const Vocabulary& vocabulary, bool& names_scene) {
    const auto has = [&draft](const char* fact) {
        return std::find(draft.facts.begin(), draft.facts.end(), fact) != draft.facts.end();
    };
    const std::string scene = scene_words(draft.seen, vocabulary);
    names_scene             = !scene.empty() && (has("obs.place") || has("obs.time"));
    if (names_scene) return scene;
    std::string words;
    for (std::size_t i = 0; i < draft.facts.size(); ++i) {
        if (draft.values[i]) append(words, value_words(draft.facts[i], *draft.values[i], vocabulary));
    }
    return words;
}

std::string subject_words(const CardSummary& seen, const Vocabulary& vocabulary) {
    std::string out;
    for (const std::string& kind : common_words(seen.subjects, seen, 2)) {
        const auto count = seen.subject_counts.find(kind);
        append(out, vocabulary.label(kind) + (count == seen.subject_counts.end() ? "" : " " + count->second.value));
    }
    return out;
}

std::string summary_words(const SituationDraft& draft, const Vocabulary& vocabulary) {
    bool              names_scene = false;
    const std::string head        = head_words(draft, vocabulary, names_scene);
    std::string       body;
    if (!names_scene) append(body, scene_words(draft.seen, vocabulary));
    append(body, subject_words(draft.seen, vocabulary));
    append(body, label_list({draft.seen.activity.value}, vocabulary, 1));
    append(body, label_list(common_words(draft.seen.mood, draft.seen, kMaxCardMoods), vocabulary, kMaxCardMoods));
    if (head.empty() || body.empty()) return head + body;
    return head + "。" + body;
}

jsonm::JsonValue words_json(const std::vector<std::string>& words) {
    auto out = jsonm::JsonValue::make_array();
    for (const std::string& word : words) out.push(jsonm::JsonValue::make_string(word));
    return out;
}

jsonm::JsonValue describe_json(const SituationDraft& draft, const Vocabulary& vocabulary) {
    const CardSummary& seen = draft.seen;
    auto               out  = jsonm::JsonValue::make_object();
    out.set("summary", jsonm::JsonValue::make_string(summary_words(draft, vocabulary)));
    const std::pair<const char*, const MemberMode*> members[] = {
        {"place", &seen.place}, {"time", &seen.time}, {"weather", &seen.weather}, {"activity", &seen.activity}};
    for (const auto& [name, member] : members) {
        if (member->said) out.set(name, jsonm::JsonValue::make_string(member->value));
    }
    if (seen.tension.said) out.set("tension", jsonm::JsonValue::make_number(seen.tension.value[0] - '0'));
    const std::vector<std::string> moods = common_words(seen.mood, seen, kMaxCardMoods);
    if (!moods.empty()) out.set("mood", words_json(moods));

    std::vector<std::string> tags;
    for (const MemberMode* member : {&seen.indoor, &seen.place, &seen.time, &seen.weather}) {
        add_word(tags, member->value);
    }
    for (const std::string& mood : moods) add_word(tags, mood);
    out.set("tags", words_json(tags));

    auto from = jsonm::JsonValue::make_object();
    from.set("observations", jsonm::JsonValue::make_number(static_cast<double>(seen.cards)));
    from.set("agree", jsonm::JsonValue::make_number(seen.agree()));
    out.set("from", std::move(from));
    return out;
}

} // namespace

std::string id_from_values(const std::vector<std::string>& facts, const std::vector<FactState>& values) {
    std::vector<std::string> parts;
    for (std::size_t i = 0; i < facts.size(); ++i) {
        if (!values[i]) continue;
        const Value& value = *values[i];
        if (value.is_string()) parts.push_back(value.s == "none" ? std::string() : value.s);
        else if (value.is_number()) parts.push_back(last_word(facts[i]) + "-" + number_text(value.n));
        else parts.push_back((value.b ? "" : "no-") + last_word(facts[i]));
    }
    return join_slugs(parts);
}

Definition draft_definition(const SituationDraft& draft, const std::vector<Need>& needs,
                            const Vocabulary& vocabulary, const AnalysisConfig& config) {
    Definition out;
    bool       names_scene = false;
    out.id                 = draft.id;
    out.title              = head_words(draft, vocabulary, names_scene);
    out.layer              = draft.layer;
    out.priority           = config.priority;
    out.needs              = needs;
    if (const ConditionCandidate* choice = draft.condition.choice()) {
        out.has_when = true;
        out.when     = choice->when;
    }
    auto source = jsonm::JsonValue::make_object();
    source.set("describe", describe_json(draft, vocabulary));
    out.source_json = detail::json_line(source);
    return out;
}

} // namespace ergo::situation::detail
