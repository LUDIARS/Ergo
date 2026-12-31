#pragma once

/// Vocabulary - the words observation cards and asset tags share (`vocabulary.json`, schema
/// clio-vocabulary-v1). Clio owns the file; this is a reader.

#include "ergo/situation/finding.h"

#include <cstddef>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

constexpr std::size_t kMaxVocabularyTags = 8192;

/// The word for "none of these": always accepted, never listed.
constexpr const char* kOtherTag = "other";

class Vocabulary {
public:
    /// True when `tag` belongs to `group`, or is "other". An alias is not a tag.
    bool has(const std::string& group, const std::string& tag) const;
    /// The word shown to people: the tag's label, or the tag itself.
    const std::string& label(const std::string& tag) const;

    void add(const std::string& tag, const std::vector<std::string>& groups, const std::string& label);
    std::size_t size() const { return tags_.size(); }

private:
    struct Entry {
        std::vector<std::string> groups;
        std::string              label;
    };
    std::map<std::string, Entry> tags_;
};

/// {"schema":"clio-vocabulary-v1","version":"1","tags":[{"tag":"harbor","groups":["place"],
///   "aliases":["port"],"label":"..."}]}. `aliases`, `version` and unknown members are not read.
/// False (with a VOC-C01 finding) when the file cannot be used.
bool parse_vocabulary(std::string_view json, Vocabulary& out, std::vector<Finding>& findings);

} // namespace ergo::situation
