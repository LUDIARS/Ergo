#include "ergo/situation/segment.h"

#include "set_parse.h"
#include "timeline.h"

#include <algorithm>
#include <utility>

namespace ergo::situation {

namespace {

using detail::make_finding;

std::size_t equal_values(const Segment& a, const Segment& b) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.values.size(); ++i) n += a.values[i] == b.values[i] ? 1u : 0u;
    return n;
}

/// Join segments[i] and segments[i + 1], keeping the values of `keep`.
void join(std::vector<Segment>& segments, std::size_t i, std::size_t keep) {
    Segment& first  = segments[i];
    Segment& second = segments[i + 1];
    if (keep == i + 1) first.values = std::move(second.values);
    first.row_end = second.row_end;
    first.t1      = second.t1;
    segments.erase(segments.begin() + static_cast<std::ptrdiff_t>(i) + 1);
}

void join_equal_neighbours(std::vector<Segment>& segments) {
    for (std::size_t i = 0; i + 1 < segments.size();) {
        if (segments[i].values == segments[i + 1].values) join(segments, i, i);
        else ++i;
    }
}

std::vector<Segment> cut(const Trace& trace, const std::vector<std::vector<FactState>>& columns) {
    std::vector<Segment> segments;
    for (std::size_t row = 0; row < trace.rows.size(); ++row) {
        std::vector<FactState> values;
        values.reserve(columns.size());
        for (const std::vector<FactState>& column : columns) values.push_back(column[row]);
        if (segments.empty() || segments.back().values != values) {
            Segment segment;
            segment.row_begin = row;
            segment.t0        = trace.rows[row].t;
            segment.values    = std::move(values);
            segments.push_back(std::move(segment));
        }
        segments.back().row_end = row + 1;
        segments.back().t1      = trace.rows[row].t + trace.length_of(row);
    }
    return segments;
}

/// Where a short segment goes: the neighbour that shares more values, then the longer one, then the one before.
bool goes_forward(const std::vector<Segment>& segments, std::size_t i) {
    if (i == 0) return true;
    if (i + 1 == segments.size()) return false;
    const std::size_t before = equal_values(segments[i], segments[i - 1]);
    const std::size_t after  = equal_values(segments[i], segments[i + 1]);
    if (before != after) return after > before;
    return segments[i + 1].length() > segments[i - 1].length();
}

std::size_t absorb_short(std::vector<Segment>& segments, std::uint64_t min_length) {
    std::size_t absorbed = 0;
    while (segments.size() > 1) {
        std::size_t shortest = 0;
        for (std::size_t i = 1; i < segments.size(); ++i) {
            if (segments[i].length() < segments[shortest].length()) shortest = i;
        }
        if (segments[shortest].length() >= min_length) break;
        if (goes_forward(segments, shortest)) join(segments, shortest, shortest + 1);
        else join(segments, shortest - 1, shortest - 1);
        ++absorbed;
        join_equal_neighbours(segments);
    }
    return absorbed;
}

/// The last screen of `before` and the first one of `after`.
void find_pair(const Trace& trace, const Segment& before, const Segment& after, Boundary& out) {
    const auto shot_of = [&trace](std::size_t row, BoundaryShot& shot) {
        shot.t    = trace.rows[row].t;
        shot.shot = trace.rows[row].shot;
    };
    bool has_before = false, has_after = false;
    for (std::size_t row = before.row_end; row > before.row_begin && !has_before; --row) {
        if (!trace.rows[row - 1].has_shot) continue;
        shot_of(row - 1, out.before);
        has_before = true;
    }
    for (std::size_t row = after.row_begin; row < after.row_end && !has_after; ++row) {
        if (!trace.rows[row].has_shot) continue;
        shot_of(row, out.after);
        has_after = true;
    }
    out.has_pair = has_before && has_after;
}

std::vector<Boundary> list_boundaries(const Trace& trace, const LayerSegments& layer) {
    std::vector<Boundary> out;
    for (std::size_t i = 1; i < layer.segments.size(); ++i) {
        const Segment& before = layer.segments[i - 1];
        const Segment& after  = layer.segments[i];
        Boundary       boundary;
        boundary.layer = layer.layer;
        boundary.t     = after.t0;
        boundary.id    = layer.layer + "@" + std::to_string(after.t0);
        find_pair(trace, before, after, boundary);
        for (std::size_t f = 0; f < layer.facts.size(); ++f) {
            if (before.values[f] != after.values[f]) {
                boundary.changed.push_back({layer.facts[f], before.values[f], after.values[f]});
            }
        }
        out.push_back(std::move(boundary));
    }
    return out;
}

void take_answers(const std::vector<BoundaryAnswer>& answers, Segmentation& result) {
    std::vector<bool> answered(result.boundaries.size(), false);
    const auto        warn = [&result](const char* code, const std::string& id, const char* message) {
        result.findings.push_back(make_finding(Severity::Warning, code, "", id, message));
    };
    for (const BoundaryAnswer& answer : answers) {
        const auto it = std::find_if(result.boundaries.begin(), result.boundaries.end(),
                                     [&answer](const Boundary& boundary) { return boundary.id == answer.id; });
        if (it == result.boundaries.end()) {
            warn("ANS-C01", answer.id, "no boundary has this id");
            continue;
        }
        if (!it->has_pair || it->before.shot.hash != answer.before_hash || it->after.shot.hash != answer.after_hash) {
            warn("ANS-C02", answer.id, "the answer is about other screens; it is not used");
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(it - result.boundaries.begin());
        if (answered[index]) {
            warn("ANS-C04", answer.id, "answered twice; the first answer is used");
            continue;
        }
        answered[index] = true;
        it->answer      = answer.answer;
        it->decision    = answer.decision;
    }
}

/// Take out the boundaries a person decided to remove, earliest first. The shorter side goes into the longer.
void remove_decided(LayerSegments& layer, std::vector<Boundary>& boundaries) {
    std::vector<Segment>& segments = layer.segments;
    const auto            starts   = [&segments](std::uint64_t t) {
        return std::find_if(segments.begin(), segments.end(), [t](const Segment& s) { return s.t0 == t; });
    };
    for (const Boundary& boundary : boundaries) {
        if (boundary.layer != layer.layer || boundary.decision != BoundaryDecision::Remove) continue;
        const auto it = starts(boundary.t);
        if (it == segments.end() || it == segments.begin()) continue;
        const std::size_t after = static_cast<std::size_t>(it - segments.begin());
        join(segments, after - 1, segments[after].length() > segments[after - 1].length() ? after : after - 1);
        join_equal_neighbours(segments);
    }
    for (Boundary& boundary : boundaries) {
        if (boundary.layer == layer.layer) boundary.removed = starts(boundary.t) == segments.end();
    }
}

} // namespace

std::size_t Segmentation::to_confirm() const {
    return static_cast<std::size_t>(std::count_if(boundaries.begin(), boundaries.end(),
                                                  [](const Boundary& boundary) { return boundary.to_confirm(); }));
}

Segmentation segment_trace(const Trace& trace, const std::vector<Observation>& cards, const AnalysisConfig& config,
                           const std::vector<BoundaryAnswer>& answers) {
    Segmentation result;
    for (const LayerRule& rule : config.layers) {
        std::vector<std::vector<FactState>> columns;
        for (const std::string& fact : rule.facts) {
            columns.push_back(detail::fact_column(trace, cards, config.confidence, fact));
        }
        std::uint64_t min_length = config.has_min_length ? config.min_length : 2 * trace.header.interval;
        if (rule.has_min_length) min_length = rule.min_length;
        LayerSegments layer;
        layer.layer    = rule.layer;
        layer.facts    = rule.facts;
        layer.segments = cut(trace, columns);
        layer.absorbed = absorb_short(layer.segments, min_length);
        std::vector<Boundary> boundaries = list_boundaries(trace, layer);
        result.boundaries.insert(result.boundaries.end(), std::make_move_iterator(boundaries.begin()),
                                 std::make_move_iterator(boundaries.end()));
        result.layers.push_back(std::move(layer));
    }
    take_answers(answers, result);
    for (LayerSegments& layer : result.layers) remove_decided(layer, result.boundaries);
    return result;
}

} // namespace ergo::situation
