#include "ergo/situation/condition.h"

#include <algorithm>

namespace ergo::situation {

namespace {

void note_missing(const std::string& fact, std::vector<std::string>* missing) {
    if (!missing) return;
    if (std::find(missing->begin(), missing->end(), fact) == missing->end()) missing->push_back(fact);
}

Tri from_bool(bool v) { return v ? Tri::True : Tri::False; }

Tri compare_number(CondOp op, double a, double b) {
    switch (op) {
        case CondOp::Eq: return from_bool(a == b);
        case CondOp::Ne: return from_bool(a != b);
        case CondOp::Lt: return from_bool(a < b);
        case CondOp::Le: return from_bool(a <= b);
        case CondOp::Gt: return from_bool(a > b);
        case CondOp::Ge: return from_bool(a >= b);
        case CondOp::In:
        case CondOp::Exists: break;
    }
    return Tri::Unknown;
}

Tri evaluate_in(const Condition& cond, const Value& fact) {
    if (cond.has_range) {
        if (!fact.is_number()) return Tri::Unknown;
        return from_bool(fact.n >= cond.range_from && fact.n < cond.range_to);
    }
    bool comparable = false;
    for (const Value& option : cond.options) {
        if (option.type != fact.type) continue;
        comparable = true;
        if (option == fact) return Tri::True;
    }
    return comparable ? Tri::False : Tri::Unknown;
}

Tri evaluate_fact(const Condition& cond, const Facts& facts, std::vector<std::string>* missing) {
    const Value* fact = facts.get(cond.fact);
    if (cond.op == CondOp::Exists) return from_bool(fact != nullptr);
    if (!fact) {
        note_missing(cond.fact, missing);
        return Tri::Unknown;
    }
    if (cond.op == CondOp::In) return evaluate_in(cond, *fact);
    // A comparison across types is Unknown: nothing is converted silently.
    if (fact->type != cond.value.type) return Tri::Unknown;
    if (fact->is_number()) return compare_number(cond.op, fact->n, cond.value.n);
    // Bools and strings only know equality.
    if (cond.op == CondOp::Eq) return from_bool(*fact == cond.value);
    if (cond.op == CondOp::Ne) return from_bool(*fact != cond.value);
    return Tri::Unknown;
}

void collect_facts(const Condition& cond, std::vector<std::string>& out) {
    if (cond.kind == CondKind::Fact) {
        if (std::find(out.begin(), out.end(), cond.fact) == out.end()) out.push_back(cond.fact);
        return;
    }
    for (const Condition& child : cond.children) collect_facts(child, out);
}

} // namespace

Tri evaluate(const Condition& cond, const Facts& facts, std::vector<std::string>* missing) {
    switch (cond.kind) {
        case CondKind::Fact:
            return evaluate_fact(cond, facts, missing);
        case CondKind::Not: {
            if (cond.children.size() != 1) return Tri::Unknown;
            const Tri inner = evaluate(cond.children.front(), facts, missing);
            if (inner == Tri::Unknown) return Tri::Unknown;
            return inner == Tri::True ? Tri::False : Tri::True;
        }
        case CondKind::All: {
            // Every child is visited (no short circuit) so `missing` lists all absent facts.
            bool any_false = false, any_unknown = false;
            for (const Condition& child : cond.children) {
                const Tri t = evaluate(child, facts, missing);
                any_false   = any_false || t == Tri::False;
                any_unknown = any_unknown || t == Tri::Unknown;
            }
            if (any_false) return Tri::False;
            return any_unknown ? Tri::Unknown : Tri::True;
        }
        case CondKind::Any: {
            bool any_true = false, any_unknown = false;
            for (const Condition& child : cond.children) {
                const Tri t = evaluate(child, facts, missing);
                any_true    = any_true || t == Tri::True;
                any_unknown = any_unknown || t == Tri::Unknown;
            }
            if (any_true) return Tri::True;
            return any_unknown ? Tri::Unknown : Tri::False;
        }
    }
    return Tri::Unknown;
}

std::size_t condition_depth(const Condition& cond) {
    std::size_t deepest = 0;
    for (const Condition& child : cond.children) deepest = std::max(deepest, condition_depth(child));
    return deepest + 1;
}

std::size_t condition_node_count(const Condition& cond) {
    std::size_t n = 1;
    for (const Condition& child : cond.children) n += condition_node_count(child);
    return n;
}

void condition_facts(const Condition& cond, std::vector<std::string>& out) { collect_facts(cond, out); }

const char* to_string(Tri value) {
    switch (value) {
        case Tri::False:   return "false";
        case Tri::True:    return "true";
        case Tri::Unknown: return "unknown";
    }
    return "unknown";
}

const char* to_string(CondOp op) {
    switch (op) {
        case CondOp::Eq:     return "eq";
        case CondOp::Ne:     return "ne";
        case CondOp::Lt:     return "lt";
        case CondOp::Le:     return "le";
        case CondOp::Gt:     return "gt";
        case CondOp::Ge:     return "ge";
        case CondOp::In:     return "in";
        case CondOp::Exists: return "exists";
    }
    return "eq";
}

} // namespace ergo::situation
