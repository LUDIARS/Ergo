// JSON form of a condition tree: parse (with the depth / node limits) and write.

#include "ergo/situation/condition.h"

#include "json_util.h"

#include <cmath>
#include <utility>

namespace ergo::situation {

namespace {

namespace jsonm = ::ergo::common::jsonm;

bool op_from_string(const std::string& text, CondOp& out) {
    static const struct { const char* name; CondOp op; } kOps[] = {
        {"eq", CondOp::Eq}, {"ne", CondOp::Ne}, {"lt", CondOp::Lt}, {"le", CondOp::Le},
        {"gt", CondOp::Gt}, {"ge", CondOp::Ge}, {"in", CondOp::In}, {"exists", CondOp::Exists},
    };
    for (const auto& entry : kOps) {
        if (text == entry.name) {
            out = entry.op;
            return true;
        }
    }
    return false;
}

struct ParseBudget {
    std::size_t nodes = 0;
};

bool parse_node(const jsonm::JsonValue& v, std::size_t depth, ParseBudget& budget, Condition& out, std::string& err);

bool parse_children(const jsonm::JsonValue& list, std::size_t depth, ParseBudget& budget, Condition& out,
                    std::string& err) {
    if (!list.is_array() || !list.a) {
        err = "all / any needs an array";
        return false;
    }
    for (const jsonm::JsonValue& item : *list.a) {
        Condition child;
        if (!parse_node(item, depth + 1, budget, child, err)) return false;
        out.children.push_back(std::move(child));
    }
    return true;
}

bool parse_in_value(const jsonm::JsonValue& v, Condition& out, std::string& err) {
    if (v.is_array() && v.a) {
        for (const jsonm::JsonValue& item : *v.a) {
            Value option;
            if (!detail::value_from_json(item, option)) {
                err = "an `in` list holds bools, numbers or strings";
                return false;
            }
            out.options.push_back(std::move(option));
        }
        return true;
    }
    if (v.is_object()) {
        const jsonm::JsonValue* from = v.find("from");
        const jsonm::JsonValue* to   = v.find("to");
        if (from && to && from->is_number() && to->is_number() && std::isfinite(from->n) && std::isfinite(to->n)) {
            out.has_range  = true;
            out.range_from = from->n;
            out.range_to   = to->n;
            return true;
        }
    }
    err = "an `in` value is a list or {\"from\": a, \"to\": b}";
    return false;
}

bool parse_fact(const jsonm::JsonValue& v, Condition& out, std::string& err) {
    out.kind = CondKind::Fact;
    out.fact = detail::string_member(v, "fact");
    if (out.fact.empty()) {
        err = "a condition node needs all / any / not / fact";
        return false;
    }
    const std::string op = detail::string_member(v, "op");
    if (!op_from_string(op, out.op)) {
        err = "unknown op '" + op + "'";
        return false;
    }
    if (out.op == CondOp::Exists) return true;
    const jsonm::JsonValue* value = v.find("value");
    if (!value) {
        err = "op '" + op + "' needs a value";
        return false;
    }
    if (out.op == CondOp::In) return parse_in_value(*value, out, err);
    if (!detail::value_from_json(*value, out.value)) {
        err = "a value is a bool, a number or a string";
        return false;
    }
    return true;
}

bool parse_node(const jsonm::JsonValue& v, std::size_t depth, ParseBudget& budget, Condition& out, std::string& err) {
    if (depth > kMaxConditionDepth) {
        err = "nested deeper than " + std::to_string(kMaxConditionDepth);
        return false;
    }
    if (++budget.nodes > kMaxConditionNodes) {
        err = "more than " + std::to_string(kMaxConditionNodes) + " nodes";
        return false;
    }
    if (!v.is_object()) {
        err = "a condition node is an object";
        return false;
    }
    if (const jsonm::JsonValue* all = v.find("all")) {
        out.kind = CondKind::All;
        return parse_children(*all, depth, budget, out, err);
    }
    if (const jsonm::JsonValue* any = v.find("any")) {
        out.kind = CondKind::Any;
        return parse_children(*any, depth, budget, out, err);
    }
    if (const jsonm::JsonValue* inner = v.find("not")) {
        out.kind = CondKind::Not;
        Condition child;
        if (!parse_node(*inner, depth + 1, budget, child, err)) return false;
        out.children.push_back(std::move(child));
        return true;
    }
    return parse_fact(v, out, err);
}

} // namespace

namespace detail {

bool condition_from_json(const jsonm::JsonValue& v, Condition& out, std::string& err) {
    ParseBudget budget;
    Condition   parsed;
    if (!parse_node(v, 1, budget, parsed, err)) return false;
    out = std::move(parsed);
    return true;
}

jsonm::JsonValue condition_to_json(const Condition& cond) {
    auto node = jsonm::JsonValue::make_object();
    if (cond.kind == CondKind::Fact) {
        node.set("fact", jsonm::JsonValue::make_string(cond.fact));
        node.set("op", jsonm::JsonValue::make_string(to_string(cond.op)));
        if (cond.op == CondOp::Exists) return node;
        if (cond.op != CondOp::In) {
            node.set("value", value_to_json(cond.value));
        } else if (cond.has_range) {
            auto range = jsonm::JsonValue::make_object();
            range.set("from", jsonm::JsonValue::make_number(cond.range_from));
            range.set("to", jsonm::JsonValue::make_number(cond.range_to));
            node.set("value", std::move(range));
        } else {
            auto list = jsonm::JsonValue::make_array();
            for (const Value& option : cond.options) list.push(value_to_json(option));
            node.set("value", std::move(list));
        }
        return node;
    }
    if (cond.kind == CondKind::Not) {
        node.set("not", cond.children.empty() ? jsonm::JsonValue::make_object()
                                              : condition_to_json(cond.children.front()));
        return node;
    }
    auto list = jsonm::JsonValue::make_array();
    for (const Condition& child : cond.children) list.push(condition_to_json(child));
    node.set(cond.kind == CondKind::All ? "all" : "any", std::move(list));
    return node;
}

} // namespace detail

bool parse_condition(std::string_view json, Condition& out, std::string& err) {
    jsonm::JsonValue root;
    if (!detail::parse_object(json, 256 * 1024, root)) {
        err = "not a JSON object";
        return false;
    }
    return detail::condition_from_json(root, out, err);
}

std::string to_json(const Condition& cond) { return jsonm::serialize(detail::condition_to_json(cond)); }

} // namespace ergo::situation
