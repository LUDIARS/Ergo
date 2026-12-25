#include "ergo/situation/observation.h"

#include "ergo/situation/stage_recipe.h"
#include "set_parse.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;
using detail::make_finding;

/// Reads the members of one card and collects everything that is wrong with it.
class CardReader {
public:
    CardReader(const Vocabulary& vocabulary, std::vector<Finding>& errors, std::vector<Finding>& warnings,
               std::string where)
        : vocabulary_(vocabulary), errors_(errors), warnings_(warnings), where_(std::move(where)) {}

    void error(const char* code, const std::string& member, std::string message) const {
        errors_.push_back(make_finding(Severity::Error, code, "", member, std::move(message)));
    }
    void warn(const char* code, const std::string& member, std::string message) const {
        warnings_.push_back(make_finding(Severity::Warning, code, "", where_ + " " + member, std::move(message)));
    }

    void required_text(const jsonm::JsonValue& obj, const char* key, const std::string& member,
                       std::string& out) const {
        const jsonm::JsonValue* v = obj.find(key);
        if (!v) error("OBS-C05", member, "is missing");
        else if (!v->is_string()) error("OBS-C03", member, "must be a string");
        else if (v->s.empty()) error("OBS-C05", member, "is empty");
        else out = v->s;
    }

    /// One word of a vocabulary group. An absent member leaves `out` empty.
    void word(const jsonm::JsonValue& obj, const char* key, const char* group, const std::string& member,
              std::string& out) const {
        if (const jsonm::JsonValue* v = obj.find(key)) check_word(*v, group, member, out);
    }

    void words(const jsonm::JsonValue* v, const char* group, const std::string& member, std::size_t limit,
               std::vector<std::string>& out) const {
        if (!v) return;
        if (!is_list(*v, member, limit)) return;
        for (std::size_t i = 0; i < v->a->size(); ++i) {
            std::string tag;
            check_word((*v->a)[i], group, member + "[" + std::to_string(i) + "]", tag);
            if (!tag.empty() && std::find(out.begin(), out.end(), tag) == out.end()) out.push_back(std::move(tag));
        }
    }

    bool is_list(const jsonm::JsonValue& v, const std::string& member, std::size_t limit) const {
        if (!v.is_array() || !v.a) {
            error("OBS-C03", member, "must be a list");
            return false;
        }
        if (v.a->size() > limit) {
            error("OBS-C04", member, "has more than " + std::to_string(limit) + " entries");
            return false;
        }
        return true;
    }

    bool flag(const jsonm::JsonValue& obj, const char* key, const std::string& member, bool& out) const {
        const jsonm::JsonValue* v = obj.find(key);
        if (!v) return false;
        if (!v->is_bool()) {
            error("OBS-C03", member, "must be true or false");
            return false;
        }
        out = v->b;
        return true;
    }

    /// A whole number in [lo, hi].
    bool whole(const jsonm::JsonValue& obj, const char* key, const std::string& member, int lo, int hi,
               int& out) const {
        const jsonm::JsonValue* v = obj.find(key);
        if (!v) return false;
        if (!v->is_number()) {
            error("OBS-C03", member, "must be a number");
            return false;
        }
        if (!std::isfinite(v->n) || std::floor(v->n) != v->n || v->n < lo || v->n > hi) {
            error("OBS-C04", member, "must be a whole number in " + std::to_string(lo) + ".." + std::to_string(hi));
            return false;
        }
        out = static_cast<int>(v->n);
        return true;
    }

    /// The object under `key`; a member of another type is reported.
    const jsonm::JsonValue* object(const jsonm::JsonValue& obj, const char* key) const {
        const jsonm::JsonValue* v = obj.find(key);
        if (!v) return nullptr;
        if (v->is_object() && v->o) return v;
        error("OBS-C03", key, "must be an object");
        return nullptr;
    }

    void unknown_members(const jsonm::JsonValue& obj, const std::set<std::string>& known,
                         const std::string& prefix) const {
        for (const auto& item : *obj.o) {
            if (known.count(item.first) == 0) warn("OBS-W01", prefix + item.first, "is not a member of a card");
        }
    }

private:
    void check_word(const jsonm::JsonValue& v, const char* group, const std::string& member, std::string& out) const {
        if (!v.is_string()) {
            error("OBS-C03", member, "must be a string");
        } else if (!vocabulary_.has(group, v.s)) {
            error("OBS-C02", member, "'" + v.s + "' is not a word of the group " + group);
        } else {
            out = v.s;
        }
    }

    const Vocabulary&     vocabulary_;
    std::vector<Finding>& errors_;
    std::vector<Finding>& warnings_;
    std::string           where_;
};

/// {"value": word} for place / time / weather / activity.
void read_value_member(const CardReader& read, const jsonm::JsonValue& root, const char* key, std::string& out) {
    const jsonm::JsonValue* obj = read.object(root, key);
    if (!obj) return;
    const std::string member = std::string(key) + ".value";
    if (!obj->find("value")) read.error("OBS-C05", member, "is missing");
    read.word(*obj, "value", key, member, out);
}

void read_light(const CardReader& read, const jsonm::JsonValue& root, Observation& out) {
    const jsonm::JsonValue* light = read.object(root, "light");
    if (!light) return;
    read.word(*light, "level", "light_level", "light.level", out.light_level);
    read.word(*light, "tone", "light_tone", "light.tone", out.light_tone);
    read.words(light->find("source"), "light_source", "light.source", kMaxCardListItems, out.light_source);
    read.unknown_members(*light, {"level", "tone", "source"}, "light.");
}

void read_subjects(const CardReader& read, const jsonm::JsonValue& root, Observation& out) {
    const jsonm::JsonValue* list = root.find("subjects");
    if (!list || !read.is_list(*list, "subjects", kMaxCardListItems)) return;
    for (std::size_t i = 0; i < list->a->size(); ++i) {
        const jsonm::JsonValue& item   = (*list->a)[i];
        const std::string       member = "subjects[" + std::to_string(i) + "]";
        if (!item.is_object() || !item.o) {
            read.error("OBS-C03", member, "must be an object");
            continue;
        }
        ObservedSubject subject;
        if (!item.find("kind")) read.error("OBS-C05", member + ".kind", "is missing");
        read.word(item, "kind", "subject", member + ".kind", subject.kind);
        read.whole(item, "count", member + ".count", 1, 9999, subject.count);
        if (!subject.kind.empty()) out.subjects.push_back(std::move(subject));
    }
}

void read_confidence(const CardReader& read, const jsonm::JsonValue& root, Observation& out) {
    static const std::set<std::string> kMembers = {"place", "time",    "weather", "light",         "subjects",
                                                   "mood",  "tension", "activity", "sound_sources", "ui"};
    const jsonm::JsonValue* confidence = read.object(root, "confidence");
    if (!confidence) return;
    for (const auto& [name, v] : *confidence->o) {
        const std::string member = "confidence." + name;
        if (!v.is_number()) {
            read.error("OBS-C03", member, "must be a number");
        } else if (!(v.n >= 0.0 && v.n <= 1.0)) {
            read.error("OBS-C04", member, "must be in 0..1");
        } else {
            out.confidence.emplace(name, v.n);
        }
    }
    read.unknown_members(*confidence, kMembers, "confidence.");
}

void read_observer(const CardReader& read, const jsonm::JsonValue& root, Observation& out) {
    if (!root.find("observer")) {
        read.error("OBS-C05", "observer", "is missing");
        return;
    }
    const jsonm::JsonValue* observer = read.object(root, "observer");
    if (!observer) return;
    read.required_text(*observer, "kind", "observer.kind", out.observer_kind);
    read.required_text(*observer, "model", "observer.model", out.observer_model);
    read.required_text(*observer, "prompt", "observer.prompt", out.observer_prompt);
}

/// The members that tie a card to its moment: t, shot, shot_hash.
void read_moment(const CardReader& read, const jsonm::JsonValue& root, const Trace& trace, Observation& out) {
    read.required_text(root, "shot", "shot", out.shot);
    if (!out.shot.empty() && !is_contained_relative_path(out.shot)) {
        read.error("OBS-C06", "shot", "'" + out.shot + "' is not a path inside the trace dir");
    }
    if (const jsonm::JsonValue* hash = root.find("shot_hash")) {
        if (hash->is_string()) out.shot_hash = hash->s;
        else read.error("OBS-C03", "shot_hash", "must be a string");
    } else {
        read.warn("OBS-W02", "shot_hash", "is missing: a replaced screen would not be noticed");
    }
    const jsonm::JsonValue* t = root.find("t");
    if (!t || !t->is_number()) {
        read.error(t ? "OBS-C03" : "OBS-C05", "t", t ? "must be a number" : "is missing");
        return;
    }
    if (!(t->n >= 0.0) || t->n > static_cast<double>(kMaxTraceTime) || std::floor(t->n) != t->n) {
        read.error("OBS-C04", "t", "must be a whole number from 0");
        return;
    }
    out.t                    = static_cast<std::uint64_t>(t->n);
    const std::ptrdiff_t row = trace.row_at(out.t);
    if (row < 0 || !trace.rows[static_cast<std::size_t>(row)].has_shot) {
        read.error("OBS-C06", "t", "the trace has no screen at " + std::to_string(out.t));
        return;
    }
    const ShotRef& shot = trace.rows[static_cast<std::size_t>(row)].shot;
    if (!out.shot.empty() && out.shot != shot.file) {
        read.error("OBS-C06", "shot", "the screen at " + std::to_string(out.t) + " is '" + shot.file + "'");
    } else if (!out.shot_hash.empty() && out.shot_hash != shot.hash) {
        read.error("OBS-C06", "shot_hash", "the card was written for another version of the screen");
    }
}

void read_card(const CardReader& read, const jsonm::JsonValue& root, const Trace& trace, Observation& out) {
    static const std::set<std::string> kMembers = {
        "schema",   "t",       "shot", "shot_hash",     "observer", "place",      "time", "weather", "light",
        "subjects", "activity", "tension", "mood", "sound_sources", "ui",       "confidence", "note"};
    read_moment(read, root, trace, out);
    read_observer(read, root, out);
    read_value_member(read, root, "place", out.place);
    read_value_member(read, root, "time", out.time);
    read_value_member(read, root, "weather", out.weather);
    read_value_member(read, root, "activity", out.activity);
    if (const jsonm::JsonValue* place = root.find("place"); place && place->is_object()) {
        out.has_indoor = read.flag(*place, "indoor", "place.indoor", out.indoor);
    }
    read_light(read, root, out);
    read_subjects(read, root, out);
    if (const jsonm::JsonValue* tension = read.object(root, "tension")) {
        if (!tension->find("value")) read.error("OBS-C05", "tension.value", "is missing");
        out.has_tension = read.whole(*tension, "value", "tension.value", 0, kMaxTension, out.tension);
    }
    read.words(root.find("mood"), "mood", "mood", kMaxCardMoods, out.mood);
    read.words(root.find("sound_sources"), "sound_source", "sound_sources", kMaxCardListItems, out.sound_sources);
    if (const jsonm::JsonValue* ui = read.object(root, "ui")) {
        for (const auto& item : *ui->o) {
            bool shown = false;
            if (read.flag(*ui, item.first.c_str(), "ui." + item.first, shown)) out.ui.emplace(item.first, shown);
        }
    }
    read_confidence(read, root, out);
    if (const jsonm::JsonValue* note = root.find("note")) {
        if (note->is_string()) out.note = note->s;
        else read.error("OBS-C03", "note", "must be a string");
    }
    read.unknown_members(root, kMembers, "");
}

bool is_blank(std::string_view line) { return line.find_first_not_of(" \t\r") == std::string_view::npos; }

} // namespace

double Observation::confidence_of(const std::string& member) const {
    const auto it = confidence.find(member);
    return it == confidence.end() ? 1.0 : it->second;
}

ObservationSet parse_observations(std::string_view jsonl, const Vocabulary& vocabulary, const Trace& trace) {
    ObservationSet          out;
    std::set<std::uint64_t> taken;
    std::size_t             line = 0;
    std::size_t             at   = 0;
    while (at < jsonl.size()) {
        std::size_t end = jsonl.find('\n', at);
        if (end == std::string_view::npos) end = jsonl.size();
        const std::string_view text = jsonl.substr(at, end - at);
        at                          = end + 1;
        ++line;
        if (is_blank(text)) continue;

        RejectedCard         rejected;
        std::vector<Finding> warnings;
        Observation          card;
        rejected.line = line;
        const CardReader read(vocabulary, rejected.reasons, warnings, "card line " + std::to_string(line));
        jsonm::JsonValue root;
        if (!detail::parse_object(text, kMaxCardLineBytes, root)) {
            read.error("OBS-C01", "", "not a JSON object (or larger than 64 KiB)");
        } else if (const std::string schema = detail::string_member(root, "schema");
                   schema != "ergo-situation-observation-v1") {
            read.error("OBS-C01", "schema", "is '" + schema + "', expected ergo-situation-observation-v1");
        } else {
            read_card(read, root, trace, card);
            if (rejected.reasons.empty() && !taken.insert(card.t).second) {
                read.error("OBS-C07", "t", "there is already a card for " + std::to_string(card.t));
            }
        }
        out.warnings.insert(out.warnings.end(), warnings.begin(), warnings.end());
        if (rejected.reasons.empty()) out.cards.push_back(std::move(card));
        else out.rejected.push_back(std::move(rejected));
    }
    std::sort(out.cards.begin(), out.cards.end(),
              [](const Observation& a, const Observation& b) { return a.t < b.t; });
    return out;
}

} // namespace ergo::situation
