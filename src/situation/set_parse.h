#pragma once

// Internal: JSON objects -> the parts of a Set. Each reader appends findings and keeps going.

#include "ergo/situation/definition.h"
#include "ergo/situation/finding.h"
#include "json_util.h"

#include <string>
#include <vector>

namespace ergo::situation::detail {

Finding make_finding(Severity severity, const char* code, const std::string& situation, const std::string& path,
                     std::string message);

/// set.json body (layers, unit, holds, transition). `path` names the file in findings.
void read_set_object(const jsonm::JsonValue& root, const std::string& path, Set& set, std::vector<Finding>& findings);
/// The `keys` list of keys.json.
void read_keys(const jsonm::JsonValue* list, const std::string& path, Set& set, std::vector<Finding>& findings);
/// The `facts` list of facts.json.
void read_facts(const jsonm::JsonValue* list, const std::string& path, Set& set, std::vector<Finding>& findings);
/// One definition object. Returns false when it has no usable id (the definition is dropped).
bool read_definition(const jsonm::JsonValue& root, const std::string& path, Definition& out,
                     std::vector<Finding>& findings);

/// A definition as JSON. `runtime_only` writes just the fields a shipping pack carries.
jsonm::JsonValue definition_to_json(const Definition& def, bool runtime_only);
jsonm::JsonValue set_object_to_json(const Set& set);
jsonm::JsonValue keys_to_json(const Set& set);

} // namespace ergo::situation::detail
