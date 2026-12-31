#include "predicate.h"

#include <algorithm>
#include <map>
#include <utility>

namespace ergo::situation::detail {

namespace {

constexpr std::size_t kMaxListedValues = 8;   // a longer list would only repeat the trace

struct ValueTime {
    Value         value;
    std::uint64_t inside  = 0;
    std::uint64_t outside = 0;
};

bool value_less(const Value& a, const Value& b) {
    if (a.type != b.type) return a.type < b.type;
    if (a.is_number()) return a.n < b.n;
    if (a.is_bool()) return !a.b && b.b;
    return a.s < b.s;
}

/// How long each value lasted inside and outside, in value order.
std::vector<ValueTime> value_times(const std::vector<FactState>& column, const RowSplit& rows) {
    const auto less = [](const Value& a, const Value& b) { return value_less(a, b); };
    std::map<Value, ValueTime, decltype(less)> times(less);
    for (std::size_t row = 0; row < column.size(); ++row) {
        if (!column[row]) continue;
        ValueTime& entry = times[*column[row]];
        entry.value      = *column[row];
        (rows.inside[row] ? entry.inside : entry.outside) += rows.length[row];
    }
    std::vector<ValueTime> out;
    for (auto& item : times) out.push_back(std::move(item.second));
    return out;
}

bool covers(std::uint64_t part, std::uint64_t total, double coverage) {
    return static_cast<double>(part) >= coverage * static_cast<double>(total);
}

/// eq or in, taking the longest values until the inside is covered.
Predicate describe_words(const std::string& fact, std::vector<ValueTime> times, const RowSplit& rows,
                         double coverage) {
    std::stable_sort(times.begin(), times.end(),
                     [](const ValueTime& a, const ValueTime& b) { return a.inside > b.inside; });
    Predicate          out;
    std::vector<Value> values;
    std::uint64_t      covered = 0;
    out.fact                   = fact;
    for (const ValueTime& entry : times) {
        if (entry.inside == 0 || (!values.empty() && covers(covered, rows.inside_total, coverage))) break;
        values.push_back(entry.value);
        covered += entry.inside;
        out.outside_hit += entry.outside;
    }
    if (values.empty() || values.size() > kMaxListedValues || !covers(covered, rows.inside_total, coverage)) return out;
    if (values.size() == 1) {
        out.nodes.push_back(fact_node(fact, CondOp::Eq, values.front()));
        return out;
    }
    std::sort(values.begin(), values.end(), value_less);
    Condition node;
    node.kind    = CondKind::Fact;
    node.fact    = fact;
    node.op      = CondOp::In;
    node.options = std::move(values);
    out.nodes.push_back(std::move(node));
    return out;
}

/// Forget inside values that also occur outside, the briefest first, as long as the rest still covers
/// the inside: at the edge of a segment a fact can lag behind what is seen by a row or two.
void drop_stragglers(std::vector<ValueTime>& times, const RowSplit& rows, double coverage) {
    std::uint64_t           covered = 0;
    std::vector<ValueTime*> shared;
    for (ValueTime& entry : times) {
        covered += entry.inside;
        if (entry.inside > 0 && entry.outside > 0) shared.push_back(&entry);
    }
    std::stable_sort(shared.begin(), shared.end(),
                     [](const ValueTime* a, const ValueTime* b) { return a->inside < b->inside; });
    for (ValueTime* entry : shared) {
        if (entry->inside == covered || !covers(covered - entry->inside, rows.inside_total, coverage)) return;
        covered -= entry->inside;
        entry->inside = 0;
    }
}

/// The span of the inside values, or - when outside values lie between them (an hour that passes
/// midnight) - everything but the widest such gap; whichever holds less outside.
Predicate describe_numbers(const std::string& fact, std::vector<ValueTime> times, const RowSplit& rows,
                           double coverage) {
    drop_stragglers(times, rows, coverage);
    Predicate out;
    out.fact = fact;
    std::vector<std::size_t> inside;
    std::uint64_t            covered = 0, outside_all = 0;
    for (std::size_t i = 0; i < times.size(); ++i) {
        outside_all += times[i].outside;
        if (times[i].inside == 0) continue;
        inside.push_back(i);
        covered += times[i].inside;
    }
    if (inside.empty() || !covers(covered, rows.inside_total, coverage)) return out;
    const std::size_t first = inside.front(), last = inside.back();
    if (first == last) {
        out.nodes.push_back(fact_node(fact, CondOp::Eq, times[first].value));
        out.outside_hit = times[first].outside;
        return out;
    }
    for (std::size_t i = first; i <= last; ++i) out.outside_hit += times[i].outside;
    std::uint64_t gap_time = 0;
    std::size_t   gap_from = first, gap_to = last;
    for (std::size_t k = 0; k + 1 < inside.size(); ++k) {
        std::uint64_t between = 0;
        for (std::size_t i = inside[k] + 1; i < inside[k + 1]; ++i) between += times[i].outside;
        if (between <= gap_time) continue;
        gap_time = between;
        gap_from = inside[k];
        gap_to   = inside[k + 1];
    }
    if (outside_all - gap_time < out.outside_hit) {
        out.outside_hit = outside_all - gap_time;
        out.nodes.push_back(group_node(CondKind::Any, {fact_node(fact, CondOp::Le, times[gap_from].value),
                                                       fact_node(fact, CondOp::Ge, times[gap_to].value)}));
        return out;
    }
    out.nodes.push_back(fact_node(fact, CondOp::Ge, times[first].value));
    out.nodes.push_back(fact_node(fact, CondOp::Le, times[last].value));
    return out;
}

} // namespace

Condition fact_node(const std::string& fact, CondOp op, Value value) {
    Condition node;
    node.kind  = CondKind::Fact;
    node.fact  = fact;
    node.op    = op;
    node.value = std::move(value);
    return node;
}

Condition group_node(CondKind kind, std::vector<Condition> children) {
    Condition node;
    node.kind     = kind;
    node.children = std::move(children);
    return node;
}

Predicate describe_fact(const std::string& fact, const std::vector<FactState>& column, const RowSplit& rows,
                        double coverage) {
    const std::vector<ValueTime> times      = value_times(column, rows);
    const bool                   all_number = std::all_of(times.begin(), times.end(), [](const ValueTime& entry) {
        return entry.value.is_number();
    });
    return all_number ? describe_numbers(fact, times, rows, coverage) : describe_words(fact, times, rows, coverage);
}

} // namespace ergo::situation::detail
