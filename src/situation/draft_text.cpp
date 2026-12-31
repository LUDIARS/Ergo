#include "draft_text.h"

#include <algorithm>

namespace ergo::situation::detail {

namespace {

constexpr std::size_t kMaxSlug = 60;   // leaves room for a "-<n>" within the 64 of an id

} // namespace

bool is_telling(const std::string& word) { return !word.empty() && word != kOtherTag && word != "none"; }

std::string slug(const std::string& text) {
    std::string out;
    for (const char c : text) {
        const char lower = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if ((lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9')) out.push_back(lower);
        else if (!out.empty() && out.back() != '-') out.push_back('-');
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

std::string join_slugs(const std::vector<std::string>& parts) {
    std::string out, last;
    for (const std::string& part : parts) {
        const std::string next = slug(part);
        if (next.empty() || next == last) continue;
        if (!out.empty()) out += '-';
        out += next;
        last = next;
    }
    if (out.size() > kMaxSlug) out.resize(kMaxSlug);
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out;
}

std::string scene_words(const CardSummary& seen, const Vocabulary& vocabulary) {
    const bool        has_time  = is_telling(seen.time.value);
    const bool        has_place = is_telling(seen.place.value);
    const std::string time      = has_time ? vocabulary.label(seen.time.value) : std::string();
    const std::string place     = has_place ? vocabulary.label(seen.place.value) : std::string();
    return has_time && has_place ? time + "の" + place : time + place;
}

std::string label_list(const std::vector<std::string>& words, const Vocabulary& vocabulary, std::size_t limit) {
    std::string out;
    std::size_t taken = 0;
    for (const std::string& word : words) {
        if (!is_telling(word)) continue;
        if (taken++ == limit) break;
        if (!out.empty()) out += "、";
        out += vocabulary.label(word);
    }
    return out;
}

std::vector<std::string> common_words(const std::vector<CountedWord>& words, const CardSummary& seen,
                                      std::size_t limit) {
    std::vector<std::string> out;
    for (const CountedWord& entry : words) {
        if (out.size() == limit) break;
        if (is_telling(entry.word) && seen.is_common(entry)) out.push_back(entry.word);
    }
    return out;
}

void add_word(std::vector<std::string>& list, const std::string& word) {
    if (is_telling(word) && std::find(list.begin(), list.end(), word) == list.end()) list.push_back(word);
}

} // namespace ergo::situation::detail
