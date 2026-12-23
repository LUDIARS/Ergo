#pragma once

// Internal JSON helpers shared by the ergo_situation translation units.

#include "ergo/common/json_min.h"
#include "ergo/situation/condition.h"
#include "ergo/situation/value.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace ergo::situation::detail {

namespace jsonm = ::ergo::common::jsonm;

/// Parse limits for every file and frame this module reads: small documents only.
jsonm::ParseLimits small_document_limits(std::size_t max_bytes);

/// Parse `text` as a JSON object within `max_bytes`.
bool parse_object(std::string_view text, std::size_t max_bytes, jsonm::JsonValue& out);

bool        value_from_json(const jsonm::JsonValue& v, Value& out);
jsonm::JsonValue value_to_json(const Value& v);

std::string string_member(const jsonm::JsonValue& obj, const char* key);
/// An integer member in [lo, hi]. False when absent; `bad` is set when present but unusable.
bool int_member(const jsonm::JsonValue& obj, const char* key, int lo, int hi, int& out, bool& bad);
/// A finite number member in [lo, hi]. Same contract as int_member.
bool number_member(const jsonm::JsonValue& obj, const char* key, double lo, double hi, double& out, bool& bad);

bool             condition_from_json(const jsonm::JsonValue& v, Condition& out, std::string& err);
jsonm::JsonValue condition_to_json(const Condition& cond);

/// FNV-1a 64.
uint64_t    fnv1a64(std::string_view bytes);
std::string hex64(uint64_t value);

} // namespace ergo::situation::detail
