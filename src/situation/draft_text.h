#pragma once

// Internal: words and ids for drafts, put together by fixed rules.

#include "ergo/situation/drafts.h"
#include "ergo/situation/vocabulary.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ergo::situation::detail {

/// A word that says something: not empty, not "other", not "none".
bool is_telling(const std::string& word);

/// [a-z0-9-]: lower case, everything else becomes one '-', none at either end.
std::string slug(const std::string& text);
/// Slugs joined with '-'; empty ones and repeats of the one before are skipped. At most 60 characters.
std::string join_slugs(const std::vector<std::string>& parts);

/// The time of day and the place as one phrase, from their labels ("夜の港"); either alone, or "".
std::string scene_words(const CardSummary& seen, const Vocabulary& vocabulary);

/// Labels of the telling words, at most `limit`, joined with "、".
std::string label_list(const std::vector<std::string>& words, const Vocabulary& vocabulary, std::size_t limit);

/// The telling words of a counted list that are common in `seen`, at most `limit`.
std::vector<std::string> common_words(const std::vector<CountedWord>& words, const CardSummary& seen,
                                      std::size_t limit);

/// Append `word` unless it says nothing or is already there.
void add_word(std::vector<std::string>& list, const std::string& word);

} // namespace ergo::situation::detail
