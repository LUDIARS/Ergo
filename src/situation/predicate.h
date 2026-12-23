#pragma once

// Internal: one fact's values inside and outside some segments -> the condition nodes that describe the inside.

#include "ergo/situation/condition.h"
#include "ergo/situation/segment.h"

#include <cstdint>
#include <string>
#include <vector>

namespace ergo::situation::detail {

/// The rows of a trace, split into inside and outside.
struct RowSplit {
    std::vector<char>          inside;    // per row
    std::vector<std::uint64_t> length;    // per row
    std::uint64_t              inside_total  = 0;
    std::uint64_t              outside_total = 0;
};

struct Predicate {
    std::string            fact;
    std::vector<Condition> nodes;             // all of them must hold; empty: the fact cannot say it
    std::uint64_t          outside_hit = 0;   // how long it also holds outside
};

/// `coverage`: the part of the inside the predicate has to hold for.
Predicate describe_fact(const std::string& fact, const std::vector<FactState>& column, const RowSplit& rows,
                        double coverage);

Condition fact_node(const std::string& fact, CondOp op, Value value);
Condition group_node(CondKind kind, std::vector<Condition> children);

} // namespace ergo::situation::detail
