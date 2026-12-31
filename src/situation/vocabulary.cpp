#include "ergo/situation/vocabulary.h"

#include "set_parse.h"

#include <algorithm>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

constexpr std::size_t kMaxVocabularyBytes = 4 * 1024 * 1024;

} // namespace

bool Vocabulary::has(const std::string& group, const std::string& tag) const {
    if (tag == kOtherTag) return true;
    const auto it = tags_.find(tag);
    if (it == tags_.end()) return false;
    const std::vector<std::string>& groups = it->second.groups;
    return std::find(groups.begin(), groups.end(), group) != groups.end();
}

const std::string& Vocabulary::label(const std::string& tag) const {
    const auto it = tags_.find(tag);
    return it == tags_.end() || it->second.label.empty() ? tag : it->second.label;
}

void Vocabulary::add(const std::string& tag, const std::vector<std::string>& groups, const std::string& label) {
    Entry& entry = tags_[tag];
    entry.groups.insert(entry.groups.end(), groups.begin(), groups.end());
    if (!label.empty()) entry.label = label;
}

bool parse_vocabulary(std::string_view json, Vocabulary& out, std::vector<Finding>& findings) {
    out             = Vocabulary{};
    const auto fail = [&findings](std::string message) {
        findings.push_back(detail::make_finding(Severity::Error, "VOC-C01", "", "vocabulary", std::move(message)));
        return false;
    };
    jsonm::JsonValue root;
    if (!detail::parse_object(json, kMaxVocabularyBytes, root)) return fail("not a JSON object (or larger than 4 MiB)");
    const std::string schema = detail::string_member(root, "schema");
    if (schema != "clio-vocabulary-v1") return fail("schema is '" + schema + "', expected clio-vocabulary-v1");
    const jsonm::JsonValue* tags = root.find("tags");
    if (!tags || !tags->is_array() || !tags->a || tags->a->size() > kMaxVocabularyTags) {
        return fail("tags must be a list of at most " + std::to_string(kMaxVocabularyTags) + " entries");
    }
    for (const jsonm::JsonValue& item : *tags->a) {
        const std::string       tag    = item.is_object() ? detail::string_member(item, "tag") : std::string();
        const jsonm::JsonValue* groups = item.is_object() ? item.find("groups") : nullptr;
        if (tag.empty() || !groups || !groups->is_array() || !groups->a) return fail("an entry needs tag and groups");
        std::vector<std::string> names;
        for (const jsonm::JsonValue& group : *groups->a) {
            if (!group.is_string()) return fail("tag '" + tag + "': groups must list names");
            names.push_back(group.s);
        }
        out.add(tag, names, detail::string_member(item, "label"));
    }
    return true;
}

} // namespace ergo::situation
