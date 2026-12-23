#include "timeline.h"

#include <utility>

namespace ergo::situation::detail {

namespace {

FactState text_or_nothing(const std::string& text) {
    if (text.empty()) return std::nullopt;
    return Value::text(text);
}

/// The most frequent value of [begin, end); the one seen first on a tie.
Value most_frequent(const std::vector<Value>& values, std::size_t begin, std::size_t end) {
    std::vector<std::pair<std::size_t, std::size_t>> counts;   // index of the first one, how often
    for (std::size_t i = begin; i < end; ++i) {
        auto it = counts.begin();
        while (it != counts.end() && values[it->first] != values[i]) ++it;
        if (it == counts.end()) counts.emplace_back(i, 1);
        else ++it->second;
    }
    auto best = counts.begin();
    for (auto it = counts.begin(); it != counts.end(); ++it) {
        if (it->second > best->second) best = it;
    }
    return values[best->first];
}

std::vector<FactState> host_column(const Trace& trace, const std::string& fact) {
    std::vector<FactState> column;
    column.reserve(trace.rows.size());
    FactState now;
    for (const TraceRow& row : trace.rows) {
        for (const std::string& name : row.gone) {
            if (name == fact) now.reset();
        }
        if (const auto it = row.facts.find(fact); it != row.facts.end()) now = it->second;
        column.push_back(now);
    }
    return column;
}

std::vector<FactState> observed_column(const Trace& trace, const std::vector<Observation>& cards,
                                       double min_confidence, const std::string& fact) {
    const std::string        member = confidence_member(fact);
    std::vector<std::size_t> rows;
    std::vector<Value>       values;
    for (const Observation& card : cards) {
        FactState value = observed_value(card, fact);
        if (!value || card.confidence_of(member) < min_confidence) continue;
        const std::ptrdiff_t row = trace.row_at(card.t);
        if (row < 0) continue;
        rows.push_back(static_cast<std::size_t>(row));
        values.push_back(std::move(*value));
    }
    settle_back_and_forth(values);
    std::vector<FactState> column(trace.rows.size());
    if (values.empty()) return column;
    std::size_t next = 0;
    for (std::size_t row = 0; row < column.size(); ++row) {
        while (next + 1 < rows.size() && rows[next + 1] <= row) ++next;
        column[row] = values[next];
    }
    return column;
}

} // namespace

FactState observed_value(const Observation& card, const std::string& fact) {
    if (fact == "obs.place") return text_or_nothing(card.place);
    if (fact == "obs.time") return text_or_nothing(card.time);
    if (fact == "obs.weather") return text_or_nothing(card.weather);
    if (fact == "obs.activity") return text_or_nothing(card.activity);
    if (fact == "obs.light.level") return text_or_nothing(card.light_level);
    if (fact == "obs.light.tone") return text_or_nothing(card.light_tone);
    if (fact == "obs.indoor" && card.has_indoor) return Value::boolean(card.indoor);
    if (fact == "obs.tension" && card.has_tension) return Value::number(card.tension);
    return std::nullopt;
}

std::string confidence_member(const std::string& fact) {
    if (fact == "obs.indoor") return "place";
    if (fact.rfind("obs.light.", 0) == 0) return "light";
    return fact.substr(4);
}

void settle_back_and_forth(std::vector<Value>& values) {
    const std::vector<Value> seen = values;
    const auto flips = [&seen](std::size_t i) {
        return i > 0 && i + 1 < seen.size() && seen[i - 1] == seen[i + 1] && seen[i] != seen[i - 1];
    };
    std::size_t i = 1;
    while (i + 1 < seen.size()) {
        if (!flips(i)) {
            ++i;
            continue;
        }
        std::size_t last = i;
        while (flips(last + 1)) ++last;
        const Value settled = most_frequent(seen, i - 1, last + 2);
        for (std::size_t j = i - 1; j <= last + 1; ++j) values[j] = settled;
        i = last + 1;
    }
}

std::vector<FactState> fact_column(const Trace& trace, const std::vector<Observation>& cards, double min_confidence,
                                   const std::string& fact) {
    if (is_reserved_fact_name(fact)) return observed_column(trace, cards, min_confidence, fact);
    return host_column(trace, fact);
}

} // namespace ergo::situation::detail
