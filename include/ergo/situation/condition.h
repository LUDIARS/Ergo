#pragma once

/// Condition - the `when` tree of a situation, evaluated with three values.
///
/// A leaf whose fact is absent, or whose fact has a type the comparison cannot use, is Unknown
/// (never True): a missing fact must not make a situation active. `exists` is the one operator
/// that answers True / False about absence.

#include "ergo/situation/facts.h"
#include "ergo/situation/value.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ergo::situation {

enum class Tri : uint8_t { False, True, Unknown };

enum class CondKind : uint8_t { All, Any, Not, Fact };
enum class CondOp : uint8_t { Eq, Ne, Lt, Le, Gt, Ge, In, Exists };

struct Condition {
    CondKind               kind = CondKind::All;
    std::vector<Condition> children;        // All / Any: 0..n, Not: exactly 1

    // kind == Fact
    std::string        fact;
    CondOp             op = CondOp::Eq;
    Value              value;               // Eq Ne Lt Le Gt Ge
    std::vector<Value> options;             // In with a list
    bool               has_range = false;   // In with {"from": a, "to": b}: a <= x < b
    double             range_from = 0.0;
    double             range_to   = 0.0;
};

/// Limits a condition read from JSON must respect (spec 3.4).
constexpr std::size_t kMaxConditionDepth = 8;
constexpr std::size_t kMaxConditionNodes = 64;

/// Evaluate against `facts`. When `missing` is given, the names of facts that were absent are
/// appended (once each). Passing nullptr allocates nothing.
Tri evaluate(const Condition& cond, const Facts& facts, std::vector<std::string>* missing = nullptr);

std::size_t condition_depth(const Condition& cond);
std::size_t condition_node_count(const Condition& cond);
/// The fact names the condition reads, in first-use order, each once.
void condition_facts(const Condition& cond, std::vector<std::string>& out);

/// Parse the JSON form ({"all":[..]} / {"any":[..]} / {"not":..} / {"fact","op","value"}).
/// False with a reason for an unknown operator, a malformed node, nesting deeper than
/// kMaxConditionDepth or more than kMaxConditionNodes nodes.
bool parse_condition(std::string_view json, Condition& out, std::string& err);
std::string to_json(const Condition& cond);

const char* to_string(Tri value);
const char* to_string(CondOp op);

} // namespace ergo::situation
