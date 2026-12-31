#include "ergo/situation/condition_candidates.h"

#include "predicate.h"
#include "timeline.h"

#include <algorithm>
#include <iterator>
#include <set>
#include <string>
#include <utility>

namespace ergo::situation {

namespace {

using detail::fact_node;
using detail::group_node;
using detail::Predicate;
using detail::RowSplit;

constexpr std::size_t kMaxPredicates   = 16;
constexpr std::size_t kMaxMarkerRanges = 32;
constexpr std::size_t kMaxMarkerWords  = 256;

RowSplit split_rows(const Trace& trace, const LayerSegments& layer, const std::vector<std::size_t>& segments) {
    RowSplit rows;
    rows.inside.assign(trace.rows.size(), 0);
    for (const std::size_t index : segments) {
        for (std::size_t row = layer.segments[index].row_begin; row < layer.segments[index].row_end; ++row) {
            rows.inside[row] = 1;
        }
    }
    for (std::size_t row = 0; row < trace.rows.size(); ++row) {
        rows.length.push_back(trace.length_of(row));
        (rows.inside[row] ? rows.inside_total : rows.outside_total) += rows.length.back();
    }
    return rows;
}

/// Evaluate `cond` at every row with the evaluator the game uses, over the recorded facts and marks.
ConditionFit measure(const Trace& trace, const RowSplit& rows, const Condition& cond) {
    std::vector<std::string> names;
    condition_facts(cond, names);
    const std::set<std::string> read(names.begin(), names.end());
    ConditionFit                fit;
    fit.inside_total  = rows.inside_total;
    fit.outside_total = rows.outside_total;
    Facts facts, marks;
    for (std::size_t row = 0; row < trace.rows.size(); ++row) {
        const TraceRow& now = trace.rows[row];
        for (const std::string& name : now.gone) facts.clear(name);
        for (const auto& [name, value] : now.facts) {
            if (read.count(name)) facts.set(name, value);
        }
        Facts visible = facts;
        for (const auto& [name, value] : now.marks) {
            if (read.count(name)) visible.set(name, value);
        }
        if (evaluate(cond, visible) != Tri::True) continue;
        (rows.inside[row] ? fit.inside_hit : fit.outside_hit) += rows.length[row];
    }
    return fit;
}

ConditionCandidate make_candidate(const Trace& trace, const RowSplit& rows, const AnalysisConfig& config,
                                  ConditionMethod method, Condition when) {
    ConditionCandidate out;
    out.method      = method;
    out.provisional = method == ConditionMethod::Marker;
    out.fit         = measure(trace, rows, when);
    out.when        = std::move(when);
    out.accepted    = out.fit.inside() >= config.accept_inside && out.fit.outside() <= config.accept_outside;
    return out;
}

std::set<std::string> mark_names(const Trace& trace) {
    std::set<std::string> names;
    for (const TraceRow& row : trace.rows) {
        for (const auto& item : row.marks) names.insert(item.first);
    }
    return names;
}

/// The facts a condition of this layer may read, in name order. Marks are not facts here.
std::vector<std::string> usable_facts(const Trace& trace, const LayerRule& rule, const std::set<std::string>& marks) {
    std::set<std::string> names(rule.condition_facts.begin(), rule.condition_facts.end());
    if (names.empty()) {
        for (const std::string& fact : rule.facts) {
            if (!is_reserved_fact_name(fact)) names.insert(fact);
        }
    }
    if (names.empty()) {
        for (const TraceRow& row : trace.rows) {
            for (const auto& item : row.facts) names.insert(item.first);
        }
    }
    std::vector<std::string> out;
    for (const std::string& name : names) {
        if (marks.count(name) == 0) out.push_back(name);
    }
    return out;
}

bool is_plain_word(const Predicate& predicate) {
    return predicate.nodes.size() == 1 && predicate.nodes[0].kind == CondKind::Fact &&
           predicate.nodes[0].op == CondOp::Eq && !predicate.nodes[0].value.is_number();
}

/// One predicate per fact that helps to tell inside from outside, in name order.
std::vector<Predicate> helpful_predicates(const Trace& trace, const RowSplit& rows, const AnalysisConfig& config,
                                          const std::vector<std::string>& facts) {
    std::vector<Predicate> out;
    for (const std::string& fact : facts) {
        Predicate predicate =
            detail::describe_fact(fact, detail::fact_column(trace, {}, 0.0, fact), rows, config.accept_inside);
        if (predicate.nodes.empty()) continue;
        // Without an outside nothing can be told apart: only what is plainly constant is worth writing down.
        const bool helps = rows.outside_total == 0 ? is_plain_word(predicate)
                                                   : predicate.outside_hit < rows.outside_total;
        if (helps) out.push_back(std::move(predicate));
    }
    if (out.size() > kMaxPredicates) {
        std::stable_sort(out.begin(), out.end(),
                         [](const Predicate& a, const Predicate& b) { return a.outside_hit < b.outside_hit; });
        out.resize(kMaxPredicates);
        std::sort(out.begin(), out.end(), [](const Predicate& a, const Predicate& b) { return a.fact < b.fact; });
    }
    return out;
}

Condition all_of(const std::vector<Predicate>& predicates) {
    std::vector<Condition> nodes;
    for (const Predicate& predicate : predicates) {
        nodes.insert(nodes.end(), predicate.nodes.begin(), predicate.nodes.end());
    }
    return group_node(CondKind::All, std::move(nodes));
}

/// Drop predicates, the least telling first, as long as the condition holds no longer outside.
std::vector<Predicate> reduce(const Trace& trace, const RowSplit& rows, std::vector<Predicate> predicates,
                              std::uint64_t outside_hit) {
    std::vector<std::string> order;
    std::vector<Predicate>   by_use = predicates;
    std::stable_sort(by_use.begin(), by_use.end(),
                     [](const Predicate& a, const Predicate& b) { return a.outside_hit > b.outside_hit; });
    for (const Predicate& predicate : by_use) order.push_back(predicate.fact);
    for (const std::string& fact : order) {
        if (predicates.size() == 1) break;
        std::vector<Predicate> fewer;
        std::copy_if(predicates.begin(), predicates.end(), std::back_inserter(fewer),
                     [&fact](const Predicate& predicate) { return predicate.fact != fact; });
        if (measure(trace, rows, all_of(fewer)).outside_hit <= outside_hit) predicates = std::move(fewer);
    }
    return predicates;
}

std::vector<FactState> mark_column(const Trace& trace, const std::string& mark) {
    std::vector<FactState> column;
    for (const TraceRow& row : trace.rows) {
        const auto it = row.marks.find(mark);
        column.push_back(it == row.marks.end() ? FactState{} : FactState{it->second});
    }
    return column;
}

/// The first mark value at or after `row`; empty when there is none before `end`.
FactState first_mark(const std::vector<FactState>& column, std::size_t row, std::size_t end) {
    for (; row < end; ++row) {
        if (column[row]) return column[row];
    }
    return std::nullopt;
}

bool only_moves_forward(const std::vector<FactState>& column) {
    const Value* last = nullptr;
    for (const FactState& state : column) {
        if (!state) continue;
        if (!state->is_number() || (last && state->n < last->n)) return false;
        last = &*state;
    }
    return last != nullptr;
}

/// [first value of the segment, first value of the next one) for every segment. False when the mark
/// does not move between the two.
bool marker_ranges(const std::string& mark, const std::vector<FactState>& column, const LayerSegments& layer,
                   const std::vector<std::size_t>& segments, Condition& out) {
    std::vector<Condition> ranges;
    for (const std::size_t index : segments) {
        const Segment&  segment = layer.segments[index];
        const FactState from    = first_mark(column, segment.row_begin, segment.row_end);
        const FactState to      = first_mark(column, segment.row_end, column.size());
        if (!from || (to && !(from->n < to->n))) return false;
        if (!to) {
            ranges.push_back(fact_node(mark, CondOp::Ge, *from));
            continue;
        }
        Condition range = fact_node(mark, CondOp::In, Value{});
        range.has_range  = true;
        range.range_from = from->n;
        range.range_to   = to->n;
        ranges.push_back(std::move(range));
    }
    if (ranges.empty() || ranges.size() > kMaxMarkerRanges) return false;
    out = ranges.size() == 1 ? std::move(ranges.front()) : group_node(CondKind::Any, std::move(ranges));
    return true;
}

/// The list of values a mark had inside, in the order they came up.
bool marker_words(const std::string& mark, const std::vector<FactState>& column, const RowSplit& rows,
                  Condition& out) {
    out = fact_node(mark, CondOp::In, Value{});
    for (std::size_t row = 0; row < column.size(); ++row) {
        if (!rows.inside[row] || !column[row]) continue;
        if (std::find(out.options.begin(), out.options.end(), *column[row]) == out.options.end()) {
            out.options.push_back(*column[row]);
        }
    }
    return !out.options.empty() && out.options.size() <= kMaxMarkerWords;
}

bool marker_condition(const std::string& mark, const Trace& trace, const LayerSegments& layer,
                      const std::vector<std::size_t>& segments, const RowSplit& rows, Condition& out) {
    const std::vector<FactState> column = mark_column(trace, mark);
    const bool words = std::any_of(column.begin(), column.end(),
                                   [](const FactState& state) { return state && !state->is_number(); });
    if (words) return marker_words(mark, column, rows, out);
    return only_moves_forward(column) && marker_ranges(mark, column, layer, segments, out);
}

} // namespace

const char* to_string(ConditionMethod method) {
    switch (method) {
        case ConditionMethod::Facts:    return "facts";
        case ConditionMethod::FactsMin: return "facts-min";
        case ConditionMethod::Marker:   return "marker";
    }
    return "facts";
}

ConditionChoice propose_condition(const Trace& trace, const LayerSegments& layer,
                                  const std::vector<std::size_t>& segments, const LayerRule& rule,
                                  const AnalysisConfig& config) {
    ConditionChoice              out;
    const RowSplit               rows  = split_rows(trace, layer, segments);
    const std::set<std::string>  marks = mark_names(trace);
    const std::vector<Predicate> predicates =
        helpful_predicates(trace, rows, config, usable_facts(trace, rule, marks));
    if (!predicates.empty()) {
        out.candidates.push_back(
            make_candidate(trace, rows, config, ConditionMethod::Facts, all_of(predicates)));
        const std::vector<Predicate> fewer = reduce(trace, rows, predicates, out.candidates[0].fit.outside_hit);
        if (fewer.size() < predicates.size()) {
            out.candidates.push_back(make_candidate(trace, rows, config, ConditionMethod::FactsMin, all_of(fewer)));
        }
    }
    const auto choose = [&out] {
        for (std::size_t i = 0; i < out.candidates.size() && out.chosen < 0; ++i) {
            if (out.candidates[i].accepted) out.chosen = static_cast<std::ptrdiff_t>(i);
        }
        return out.chosen >= 0;
    };
    if (choose()) return out;
    std::vector<std::string> names = config.markers;
    if (names.empty()) names.assign(marks.begin(), marks.end());
    for (const std::string& mark : names) {
        Condition when;
        if (!marker_condition(mark, trace, layer, segments, rows, when)) continue;
        out.candidates.push_back(make_candidate(trace, rows, config, ConditionMethod::Marker, std::move(when)));
    }
    choose();
    return out;
}

} // namespace ergo::situation
