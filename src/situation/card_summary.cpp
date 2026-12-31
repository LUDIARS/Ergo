// What a group of observation cards says together.

#include "ergo/situation/drafts.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ergo::situation {

namespace {

/// Counts words and keeps the order they came up in.
class WordCounter {
public:
    void add(const std::string& word) {
        for (CountedWord& entry : words_) {
            if (entry.word != word) continue;
            ++entry.count;
            return;
        }
        words_.push_back({word, 1});
    }

    MemberMode mode() const {
        MemberMode out;
        for (const CountedWord& entry : words_) {
            out.said += entry.count;
            if (entry.count <= out.count) continue;
            out.value = entry.word;
            out.count = entry.count;
        }
        return out;
    }

    std::vector<CountedWord> ranked() const {
        std::vector<CountedWord> out = words_;
        std::sort(out.begin(), out.end(), [](const CountedWord& a, const CountedWord& b) {
            return a.count != b.count ? a.count > b.count : a.word < b.word;
        });
        return out;
    }

private:
    std::vector<CountedWord> words_;
};

void add_said(WordCounter& counter, const std::string& word) {
    if (!word.empty()) counter.add(word);
}

} // namespace

double CardSummary::agree() const {
    double      sum  = 0.0;
    std::size_t said = 0;
    for (const MemberMode* member : {&place, &time, &weather, &activity, &tension}) {
        if (member->said == 0) continue;
        sum += member->share();
        ++said;
    }
    return said ? std::round(sum / static_cast<double>(said) * 10000.0) / 10000.0 : 0.0;
}

CardSummary summarize_cards(const std::vector<const Observation*>& cards, double min_confidence) {
    CardSummary                        out;
    WordCounter                        place, time, weather, activity, level, tone, indoor, tension;
    WordCounter                        mood, light_source, sounds, subjects;
    std::map<std::string, WordCounter> subject_counts;
    for (const Observation* card : cards) {
        const auto sure = [&](const char* member) { return card->confidence_of(member) >= min_confidence; };
        ++out.cards;
        out.shots.push_back(card->shot);
        if (sure("place")) {
            add_said(place, card->place);
            if (card->has_indoor) indoor.add(card->indoor ? "indoor" : "outdoor");
        }
        if (sure("time")) add_said(time, card->time);
        if (sure("weather")) add_said(weather, card->weather);
        if (sure("activity")) add_said(activity, card->activity);
        if (sure("light")) {
            add_said(level, card->light_level);
            add_said(tone, card->light_tone);
            for (const std::string& word : card->light_source) light_source.add(word);
        }
        if (sure("tension") && card->has_tension) tension.add(std::to_string(card->tension));
        if (sure("mood")) {
            for (const std::string& word : card->mood) mood.add(word);
        }
        if (sure("sound_sources")) {
            for (const std::string& word : card->sound_sources) {
                sounds.add(word);
                out.sound_shots[word].push_back(card->shot);
            }
        }
        if (sure("subjects")) {
            for (const ObservedSubject& subject : card->subjects) {
                subjects.add(subject.kind);
                if (subject.count > 0) subject_counts[subject.kind].add(std::to_string(subject.count));
            }
        }
    }
    out.place         = place.mode();
    out.time          = time.mode();
    out.weather       = weather.mode();
    out.activity      = activity.mode();
    out.light_level   = level.mode();
    out.light_tone    = tone.mode();
    out.indoor        = indoor.mode();
    out.tension       = tension.mode();
    out.mood          = mood.ranked();
    out.light_source  = light_source.ranked();
    out.sound_sources = sounds.ranked();
    out.subjects      = subjects.ranked();
    for (const auto& [kind, counter] : subject_counts) out.subject_counts.emplace(kind, counter.mode());
    return out;
}

} // namespace ergo::situation
