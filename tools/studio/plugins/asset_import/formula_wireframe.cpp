#include "formula_wireframe.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <unordered_map>
#include <utility>

namespace ergo::studio::plugins::asset_import {
namespace {

// Port of the Eigenloft prototype (eigenloft_proto.py), which mirrors
// Figmentum's fit/{slice_scan,lobe_track,efd,eigen_shape,eigenloft_fit}.h.
// See formula_wireframe.h for the mapping and the deliberate deviations
// (loosened lobe gates, centroid folded into PCA, no open_shell/ribbon).
// Everything below works in metres; only the emitted vertices are
// normalized.

constexpr double kPi = 3.14159265358979323846;
constexpr double kChainEps = 1e-5;   // endpoint match eps (slice_scan.h)
constexpr int kMinSlices = 4;        // kMinSlices: thin parts still scanned
constexpr double kMinContourLength = 2e-4;

using Vec2 = std::array<double, 2>;

Vec2 sub(Vec2 a, Vec2 b) { return {a[0] - b[0], a[1] - b[1]}; }
double norm(Vec2 a) { return std::sqrt(a[0] * a[0] + a[1] * a[1]); }

struct Tri {
    double v[3][3];  // metres, (x, y, z)
};

struct Contour {
    std::vector<Vec2> poly;  // (x, z) at the slice height
    bool closed = false;
    bool closed_by_gap = false;
    Vec2 centroid{0, 0};
    double area = 0;
    double length = 0;
};

struct Slice {
    double y = 0;
    std::vector<Contour> contours;
};

struct ScanStats {
    std::size_t slices = 0;
    std::size_t closed = 0;
    std::size_t open = 0;
    std::size_t closed_by_gap = 0;
    std::size_t discarded_tiny = 0;
    std::size_t branches = 0;
    double open_length = 0;
    double closed_length = 0;
    double dy_eff = 0;
};

// --- slice_scan: chaining ---------------------------------------------------

struct KeyHash {
    std::size_t operator()(const std::int64_t k[2]) const noexcept {
        std::uint64_t h = static_cast<std::uint64_t>(k[0]) * 0x9E3779B97F4A7C15ull;
        h ^= static_cast<std::uint64_t>(k[1]) + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2);
        return static_cast<std::size_t>(h);
    }
};
struct KeyEq {
    bool operator()(const std::int64_t a[2], const std::int64_t b[2]) const noexcept {
        return a[0] == b[0] && a[1] == b[1];
    }
};
using Key = std::array<std::int64_t, 2>;
struct ArrayKeyHash {
    std::size_t operator()(const Key& k) const noexcept { return KeyHash{}(k.data()); }
};

Key chain_key(Vec2 p) {
    return {static_cast<std::int64_t>(std::llround(p[0] / kChainEps)),
            static_cast<std::int64_t>(std::llround(p[1] / kChainEps))};
}

// Chain intersection segments into polylines by endpoint match (greedy, in
// segment order, exactly as the prototype). Returns (poly, closed) pairs;
// branch_nodes counts endpoints where more than two segments meet.
std::vector<std::pair<std::vector<Vec2>, bool>> chain_segments(
        const std::vector<Vec2>& p0, const std::vector<Vec2>& p1,
        std::size_t& branch_nodes) {
    std::vector<std::pair<std::vector<Vec2>, bool>> out;
    if (p0.empty()) return out;
    std::vector<Key> keys0(p0.size()), keys1(p1.size());
    for (std::size_t i = 0; i < p0.size(); ++i) {
        keys0[i] = chain_key(p0[i]);
        keys1[i] = chain_key(p1[i]);
    }
    std::unordered_map<Key, std::vector<std::pair<std::size_t, int>>, ArrayKeyHash> incident;
    incident.reserve(p0.size() * 2);
    for (std::size_t i = 0; i < p0.size(); ++i) {
        incident[keys0[i]].push_back({i, 0});
        incident[keys1[i]].push_back({i, 1});
    }
    for (const auto& [key, ends] : incident)
        if (ends.size() > 2) ++branch_nodes;

    std::vector<char> used(p0.size(), 0);
    // Grow the path from one end; returns true when it closed the loop.
    auto extend = [&](std::vector<Key>& path_keys, std::vector<Vec2>& path_pts,
                      bool at_front) {
        while (true) {
            const Key cur = at_front ? path_keys.front() : path_keys.back();
            const auto it = incident.find(cur);
            if (it == incident.end()) return false;
            std::pair<std::size_t, int> next{SIZE_MAX, 0};
            for (const auto& cand : it->second) {
                if (!used[cand.first]) { next = cand; break; }
            }
            if (next.first == SIZE_MAX) return false;
            const std::size_t seg = next.first;
            used[seg] = 1;
            const Key other_key = next.second == 0 ? keys1[seg] : keys0[seg];
            const Vec2 other_pt = next.second == 0 ? p1[seg] : p0[seg];
            const Key far_key = at_front ? path_keys.back() : path_keys.front();
            if (other_key == far_key && path_pts.size() >= 3) return true;
            if (at_front) {
                path_keys.insert(path_keys.begin(), other_key);
                path_pts.insert(path_pts.begin(), other_pt);
            } else {
                path_keys.push_back(other_key);
                path_pts.push_back(other_pt);
            }
        }
    };

    for (std::size_t i = 0; i < p0.size(); ++i) {
        if (used[i]) continue;
        used[i] = 1;
        std::vector<Key> path_keys{keys0[i], keys1[i]};
        std::vector<Vec2> path_pts{p0[i], p1[i]};
        bool closed = extend(path_keys, path_pts, false);
        if (!closed) closed = extend(path_keys, path_pts, true);
        out.push_back({std::move(path_pts), closed});
    }
    return out;
}

void contour_metrics(Contour& c) {
    const auto& poly = c.poly;
    double length = 0;
    const std::size_t n = poly.size();
    const std::size_t edges = c.closed ? n : (n > 0 ? n - 1 : 0);
    for (std::size_t i = 0; i < edges; ++i)
        length += norm(sub(poly[(i + 1) % n], poly[i]));
    c.length = length;
    if (c.closed && n >= 3) {
        double area2 = 0, cx = 0, cz = 0;
        for (std::size_t i = 0; i < n; ++i) {
            const Vec2 a = poly[i];
            const Vec2 b = poly[(i + 1) % n];
            const double cross = a[0] * b[1] - b[0] * a[1];
            area2 += cross;
            cx += (a[0] + b[0]) * cross;
            cz += (a[1] + b[1]) * cross;
        }
        c.area = std::abs(area2) * 0.5;
        if (std::abs(area2) > 1e-12) {
            c.centroid = {cx / (3.0 * area2), cz / (3.0 * area2)};
        } else {
            Vec2 mean{0, 0};
            for (const Vec2 p : poly) { mean[0] += p[0]; mean[1] += p[1]; }
            c.centroid = {mean[0] / static_cast<double>(n),
                          mean[1] / static_cast<double>(n)};
        }
    } else {
        c.area = 0;
        Vec2 mean{0, 0};
        for (const Vec2 p : poly) { mean[0] += p[0]; mean[1] += p[1]; }
        if (n > 0)
            c.centroid = {mean[0] / static_cast<double>(n),
                          mean[1] / static_cast<double>(n)};
    }
}

// Horizontal scan of one part (slice_scan.h scanMesh): planes at
// ymin + (k+0.5)*dy_eff (half-cell offset), dy_eff shrunk so thin parts
// still get kMinSlices planes. Triangles are bucketed by the planes they
// straddle, so cost follows incidences, not slices x triangles.
std::vector<Slice> slice_part(const std::vector<Tri>& tris, double dy,
                              double close_gap, ScanStats& stats) {
    std::vector<Slice> slices;
    if (tris.empty()) return slices;
    double ymin = tris[0].v[0][1], ymax = ymin;
    for (const Tri& t : tris)
        for (const auto& v : t.v) {
            ymin = std::min(ymin, v[1]);
            ymax = std::max(ymax, v[1]);
        }
    const double height = ymax - ymin;
    if (!(height > 0)) return slices;
    const double dy_eff = height >= kMinSlices * dy
        ? dy : std::max(height / kMinSlices, 1e-6);
    stats.dy_eff = dy_eff;
    std::vector<double> ys;
    for (int k = 0;; ++k) {
        const double y = ymin + (k + 0.5) * dy_eff;
        if (!(y < ymax)) break;
        ys.push_back(y);
    }
    stats.slices = ys.size();
    if (ys.empty()) return slices;

    // Bucket triangles by straddled planes: plane k at ys[0] + k*dy_eff,
    // straddled iff tri_ymin < y_k < tri_ymax.
    std::vector<std::vector<std::size_t>> buckets(ys.size());
    for (std::size_t i = 0; i < tris.size(); ++i) {
        double lo = tris[i].v[0][1], hi = lo;
        for (const auto& v : tris[i].v) {
            lo = std::min(lo, v[1]);
            hi = std::max(hi, v[1]);
        }
        long k_lo = static_cast<long>(std::floor((lo - ys[0]) / dy_eff)) + 1;
        long k_hi = static_cast<long>(std::ceil((hi - ys[0]) / dy_eff)) - 1;
        k_lo = std::max<long>(k_lo, 0);
        k_hi = std::min<long>(k_hi, static_cast<long>(ys.size()) - 1);
        for (long k = k_lo; k <= k_hi; ++k)
            buckets[static_cast<std::size_t>(k)].push_back(i);
    }

    slices.reserve(ys.size());
    std::vector<Vec2> seg0, seg1;
    for (std::size_t k = 0; k < ys.size(); ++k) {
        Slice slice;
        slice.y = ys[k];
        seg0.clear();
        seg1.clear();
        for (const std::size_t ti : buckets[k]) {
            const Tri& t = tris[ti];
            Vec2 pts[2];
            int hits = 0;
            for (int e = 0; e < 3; ++e) {
                const double* a = t.v[e];
                const double* b = t.v[(e + 1) % 3];
                const double da = a[1] - slice.y;
                const double db = b[1] - slice.y;
                if (da * db < 0) {
                    const double s = da / (da - db);
                    if (hits < 2)
                        pts[hits] = {a[0] + s * (b[0] - a[0]),
                                     a[2] + s * (b[2] - a[2])};
                    ++hits;
                }
            }
            if (hits == 2 && norm(sub(pts[1], pts[0])) > 1e-7) {
                seg0.push_back(pts[0]);
                seg1.push_back(pts[1]);
            }
        }
        if (!seg0.empty()) {
            auto chained = chain_segments(seg0, seg1, stats.branches);
            for (auto& [poly, closed] : chained) {
                Contour c;
                c.poly = std::move(poly);
                c.closed = closed;
                if (!c.closed && c.poly.size() >= 3) {
                    const double gap = norm(sub(c.poly.front(), c.poly.back()));
                    if (gap <= close_gap) {
                        c.closed = true;
                        c.closed_by_gap = true;
                        if (gap < 1e-9) c.poly.pop_back();
                    }
                }
                contour_metrics(c);
                if (c.poly.size() < 3 || c.length < kMinContourLength) {
                    ++stats.discarded_tiny;
                    continue;
                }
                if (c.closed) {
                    ++stats.closed;
                    stats.closed_length += c.length;
                    if (c.closed_by_gap) ++stats.closed_by_gap;
                } else {
                    ++stats.open;
                    stats.open_length += c.length;
                }
                slice.contours.push_back(std::move(c));
            }
        }
        slices.push_back(std::move(slice));
    }
    return slices;
}

// --- lobe_track ---------------------------------------------------------------

struct LobeItem {
    double y;
    const Contour* contour;
};
using Lobe = std::vector<LobeItem>;

// Greedy centroid matching of closed contours across adjacent slices
// (lobe_track.h, loosened full-body gates; see header). One side of a
// split/merge continues the track, the other starts/ends a lobe. Tracks
// shorter than track_min_slices are dropped and counted.
std::vector<Lobe> track_lobes(const std::vector<Slice>& slices, double dy_eff,
                              const FormulaWireframeParams& params,
                              std::size_t& dropped_lobes,
                              std::size_t& dropped_contours) {
    struct Track {
        Lobe items;
        long last_slice = -1;
    };
    std::vector<Track> tracks;
    for (std::size_t k = 0; k < slices.size(); ++k) {
        const double y = slices[k].y;
        std::vector<const Contour*> closed;
        for (const Contour& c : slices[k].contours)
            if (c.closed) closed.push_back(&c);
        std::vector<std::size_t> active;
        for (std::size_t i = 0; i < tracks.size(); ++i)
            if (tracks[i].last_slice == static_cast<long>(k) - 1) active.push_back(i);
        struct Pair { double score; std::size_t track; std::size_t contour; };
        std::vector<Pair> pairs;
        for (std::size_t ti = 0; ti < active.size(); ++ti) {
            const Contour& prev = *tracks[active[ti]].items.back().contour;
            const double r1 = std::sqrt(std::max(prev.area, 1e-9) / kPi);
            for (std::size_t ci = 0; ci < closed.size(); ++ci) {
                const Contour& c = *closed[ci];
                const double r2 = std::sqrt(std::max(c.area, 1e-9) / kPi);
                const double dist = norm(sub(c.centroid, prev.centroid));
                const double gate = std::max(
                    {params.track_gate_floor_m,
                     params.track_gate_dy_factor * dy_eff,
                     params.track_radius_factor * std::max(r1, r2)});
                const double ratio = std::max(prev.area, c.area)
                    / std::max(std::min(prev.area, c.area), 1e-9);
                if (dist <= gate && ratio <= params.track_area_ratio)
                    pairs.push_back({dist / gate, ti, ci});
            }
        }
        std::sort(pairs.begin(), pairs.end(),
                  [](const Pair& a, const Pair& b) { return a.score < b.score; });
        std::vector<char> used_t(active.size(), 0), used_c(closed.size(), 0);
        for (const Pair& p : pairs) {
            if (used_t[p.track] || used_c[p.contour]) continue;
            used_t[p.track] = used_c[p.contour] = 1;
            Track& track = tracks[active[p.track]];
            track.items.push_back({y, closed[p.contour]});
            track.last_slice = static_cast<long>(k);
        }
        for (std::size_t ci = 0; ci < closed.size(); ++ci)
            if (!used_c[ci])
                tracks.push_back({{{y, closed[ci]}}, static_cast<long>(k)});
    }
    std::vector<Lobe> lobes;
    for (Track& track : tracks) {
        if (static_cast<int>(track.items.size()) >= params.track_min_slices) {
            lobes.push_back(std::move(track.items));
        } else {
            ++dropped_lobes;
            dropped_contours += track.items.size();
        }
    }
    return lobes;
}

// --- efd ----------------------------------------------------------------------

// Phase alignment (efd.h alignContourStart): CCW in (x, z), start at the
// first +x ray crossing from the centroid; falls back to the max-x point.
// Then arc-length resample to `samples` points. Empty on degenerate input.
std::vector<Vec2> align_and_resample(const std::vector<Vec2>& poly_in,
                                     Vec2 centroid, int samples,
                                     bool& fallback) {
    fallback = false;
    std::vector<Vec2> p = poly_in;
    const std::size_t n = p.size();
    double area2 = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const Vec2 a = p[i];
        const Vec2 b = p[(i + 1) % n];
        area2 += a[0] * b[1] - b[0] * a[1];
    }
    if (area2 < 0) std::reverse(p.begin(), p.end());

    bool aligned = false;
    double best_x = 0;
    std::size_t best_j = 0;
    double best_t = 0;
    for (std::size_t j = 0; j < n; ++j) {
        const Vec2 a = p[j];
        const Vec2 b = p[(j + 1) % n];
        const double dz1 = a[1] - centroid[1];
        const double dz2 = b[1] - centroid[1];
        const bool crosses = (dz1 <= 0 && dz2 > 0) || (dz2 <= 0 && dz1 > 0);
        if (!crosses) continue;
        const double t = dz1 / (dz1 - dz2);
        const double hit_x = a[0] + t * (b[0] - a[0]);
        if (hit_x > centroid[0] + 1e-9 && (!aligned || hit_x < best_x)) {
            aligned = true;
            best_x = hit_x;
            best_j = j;
            best_t = t;
        }
    }
    if (aligned) {
        const Vec2 a = p[best_j];
        const Vec2 b = p[(best_j + 1) % n];
        const Vec2 start{a[0] + best_t * (b[0] - a[0]),
                         a[1] + best_t * (b[1] - a[1])};
        std::vector<Vec2> rotated;
        rotated.reserve(n + 1);
        rotated.push_back(start);
        for (std::size_t i = 0; i < n; ++i)
            rotated.push_back(p[(best_j + 1 + i) % n]);
        p = std::move(rotated);
    } else {
        fallback = true;
        std::size_t j = 0;
        for (std::size_t i = 1; i < n; ++i)
            if (p[i][0] > p[j][0]) j = i;
        std::rotate(p.begin(), p.begin() + static_cast<long>(j), p.end());
    }

    // Arc-length resample (closed).
    const std::size_t m = p.size();
    std::vector<double> cum(m + 1, 0);
    for (std::size_t i = 0; i < m; ++i)
        cum[i + 1] = cum[i] + norm(sub(p[(i + 1) % m], p[i]));
    const double total = cum[m];
    if (!(total > 0)) return {};
    std::vector<Vec2> pts;
    pts.reserve(static_cast<std::size_t>(samples));
    std::size_t seg = 0;
    for (int s = 0; s < samples; ++s) {
        const double target = total * s / samples;
        while (seg + 1 < m && cum[seg + 1] < target) ++seg;
        const double seg_len = cum[seg + 1] - cum[seg];
        const double t = seg_len > 0 ? (target - cum[seg]) / seg_len : 0;
        const Vec2 a = p[seg];
        const Vec2 b = p[(seg + 1) % m];
        pts.push_back({a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])});
    }
    return pts;
}

// Kuhl-Giardina analytic EFD of a resampled closed contour (efd.h).
// Returns [dcx, dcz, a1,b1,c1,d1, a2,...] with
// x(t) = dcx + sum a_n cos(2 pi n t) + b_n sin(2 pi n t), t = arc fraction.
std::vector<double> efd_coeffs(const std::vector<Vec2>& pts, int harmonics) {
    const int dim = 2 + 4 * harmonics;
    std::vector<double> out(static_cast<std::size_t>(dim), 0);
    const std::size_t s_count = pts.size();
    std::vector<double> dt(s_count), cum(s_count + 1, 0);
    for (std::size_t i = 0; i < s_count; ++i) {
        dt[i] = std::max(norm(sub(pts[(i + 1) % s_count], pts[i])), 1e-12);
        cum[i + 1] = cum[i] + dt[i];
    }
    const double total = cum[s_count];
    if (!(total > 0)) return out;
    double dcx = 0, dcz = 0;
    for (std::size_t i = 0; i < s_count; ++i) {
        const Vec2 a = pts[i];
        const Vec2 b = pts[(i + 1) % s_count];
        dcx += dt[i] * 0.5 * (a[0] + b[0]);
        dcz += dt[i] * 0.5 * (a[1] + b[1]);
    }
    out[0] = dcx / total;
    out[1] = dcz / total;
    for (int n = 1; n <= harmonics; ++n) {
        const double coef = total / (2.0 * kPi * kPi * n * n);
        double a = 0, b = 0, c = 0, d = 0;
        for (std::size_t i = 0; i < s_count; ++i) {
            const double phase0 = 2.0 * kPi * n * cum[i] / total;
            const double phase1 = 2.0 * kPi * n * cum[i + 1] / total;
            const double cos_d = std::cos(phase1) - std::cos(phase0);
            const double sin_d = std::sin(phase1) - std::sin(phase0);
            const Vec2 slope{(pts[(i + 1) % s_count][0] - pts[i][0]) / dt[i],
                             (pts[(i + 1) % s_count][1] - pts[i][1]) / dt[i]};
            a += slope[0] * cos_d;
            b += slope[0] * sin_d;
            c += slope[1] * cos_d;
            d += slope[1] * sin_d;
        }
        const std::size_t j = static_cast<std::size_t>(2 + 4 * (n - 1));
        out[j] = coef * a;
        out[j + 1] = coef * b;
        out[j + 2] = coef * c;
        out[j + 3] = coef * d;
    }
    return out;
}

// Parseval contour RMS (metres) of a coefficient residual vector:
// sqrt(dcx^2 + dcz^2 + 0.5 * sum(harmonic coeffs^2)).
double weighted_norm(const double* v, int dim) {
    double sum = v[0] * v[0] + v[1] * v[1];
    for (int i = 2; i < dim; ++i) sum += 0.5 * v[i] * v[i];
    return std::sqrt(sum);
}

// Reconstruct `samples` contour points from a coefficient vector.
std::vector<Vec2> recon_contour(const std::vector<double>& coeff, int harmonics,
                                int samples) {
    std::vector<Vec2> pts(static_cast<std::size_t>(samples));
    for (int s = 0; s < samples; ++s) {
        const double t = static_cast<double>(s) / samples;
        double x = coeff[0], z = coeff[1];
        for (int n = 1; n <= harmonics; ++n) {
            const double co = std::cos(2.0 * kPi * n * t);
            const double si = std::sin(2.0 * kPi * n * t);
            const std::size_t j = static_cast<std::size_t>(2 + 4 * (n - 1));
            x += coeff[j] * co + coeff[j + 1] * si;
            z += coeff[j + 2] * co + coeff[j + 3] * si;
        }
        pts[static_cast<std::size_t>(s)] = {x, z};
    }
    return pts;
}

// --- eigen_shape ----------------------------------------------------------------

// Eigendecomposition of a symmetric matrix by cyclic Jacobi rotations.
// Returns eigenvalues in descending order and the matching eigenvectors as
// rows (orthonormal). Deterministic; dim <= 66 here, so this is cheap and
// avoids an SVD dependency (eigen_shape.h pcaFit).
void jacobi_eigen(std::vector<double> a, int dim,
                  std::vector<double>& values,
                  std::vector<std::vector<double>>& vectors) {
    std::vector<double> v(static_cast<std::size_t>(dim * dim), 0);
    for (int i = 0; i < dim; ++i) v[static_cast<std::size_t>(i * dim + i)] = 1;
    auto at = [&](std::vector<double>& m, int r, int c) -> double& {
        return m[static_cast<std::size_t>(r * dim + c)];
    };
    for (int sweep = 0; sweep < 30; ++sweep) {
        double off = 0;
        for (int i = 0; i < dim; ++i)
            for (int j = i + 1; j < dim; ++j) off += at(a, i, j) * at(a, i, j);
        if (off < 1e-28) break;
        for (int p = 0; p < dim; ++p) {
            for (int q = p + 1; q < dim; ++q) {
                const double apq = at(a, p, q);
                if (std::abs(apq) < 1e-18) continue;
                const double app = at(a, p, p);
                const double aqq = at(a, q, q);
                const double tau = (aqq - app) / (2.0 * apq);
                const double t = (tau >= 0 ? 1.0 : -1.0)
                    / (std::abs(tau) + std::sqrt(1.0 + tau * tau));
                const double c = 1.0 / std::sqrt(1.0 + t * t);
                const double s = t * c;
                for (int k = 0; k < dim; ++k) {
                    const double akp = at(a, k, p);
                    const double akq = at(a, k, q);
                    at(a, k, p) = c * akp - s * akq;
                    at(a, k, q) = s * akp + c * akq;
                }
                for (int k = 0; k < dim; ++k) {
                    const double apk = at(a, p, k);
                    const double aqk = at(a, q, k);
                    at(a, p, k) = c * apk - s * aqk;
                    at(a, q, k) = s * apk + c * aqk;
                }
                for (int k = 0; k < dim; ++k) {
                    const double vkp = at(v, k, p);
                    const double vkq = at(v, k, q);
                    at(v, k, p) = c * vkp - s * vkq;
                    at(v, k, q) = s * vkp + c * vkq;
                }
            }
        }
    }
    std::vector<int> order(static_cast<std::size_t>(dim));
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int i, int j) {
        return at(a, i, i) > at(a, j, j);
    });
    values.clear();
    vectors.clear();
    for (const int idx : order) {
        values.push_back(at(a, idx, idx));
        std::vector<double> vec(static_cast<std::size_t>(dim));
        for (int k = 0; k < dim; ++k) vec[static_cast<std::size_t>(k)] = at(v, k, idx);
        vectors.push_back(std::move(vec));
    }
}

// Douglas-Peucker on the weight curves w(y) (eigen_shape.h decimateCurve):
// the error of linear interpolation between knots is measured in contour
// metres through the gram matrix G = modes * diag(1,1,.5,...) * modes^T.
// Returns the kept knot indices.
std::vector<std::size_t> decimate_knots(
        const std::vector<double>& ys,
        const std::vector<std::vector<double>>& weights,  // [slice][mode]
        const std::vector<std::vector<double>>& gram, double tol) {
    const std::size_t n = ys.size();
    const std::size_t modes = weights.empty() ? 0 : weights[0].size();
    if (n <= 2 || modes == 0) {
        std::vector<std::size_t> all(n);
        std::iota(all.begin(), all.end(), std::size_t{0});
        return all;
    }
    std::vector<char> keep(n, 0);
    keep[0] = keep[n - 1] = 1;
    std::vector<std::pair<std::size_t, std::size_t>> stack{{0, n - 1}};
    while (!stack.empty()) {
        const auto [i, j] = stack.back();
        stack.pop_back();
        if (j - i < 2) continue;
        double best_err = -1;
        std::size_t best = i;
        for (std::size_t m = i + 1; m < j; ++m) {
            const double frac = (ys[m] - ys[i]) / (ys[j] - ys[i]);
            double err2 = 0;
            for (std::size_t a = 0; a < modes; ++a) {
                const double dw_a = weights[i][a]
                    + frac * (weights[j][a] - weights[i][a]) - weights[m][a];
                for (std::size_t b = 0; b < modes; ++b) {
                    const double dw_b = weights[i][b]
                        + frac * (weights[j][b] - weights[i][b]) - weights[m][b];
                    err2 += dw_a * gram[a][b] * dw_b;
                }
            }
            const double err = std::sqrt(std::max(err2, 0.0));
            if (err > best_err) { best_err = err; best = m; }
        }
        if (best_err > tol) {
            keep[best] = 1;
            stack.push_back({i, best});
            stack.push_back({best, j});
        }
    }
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < n; ++i)
        if (keep[i]) out.push_back(i);
    return out;
}

struct LobeFit {
    int harmonics = 0;
    std::vector<double> mean;                        // dim
    std::vector<std::vector<double>> modes;          // [K][dim]
    std::vector<double> knot_ys;
    std::vector<std::vector<double>> knot_w;         // [knot][K]
    std::size_t params = 0;
    bool capped = false;  // shapeTol unmet at max_modes (split candidate)
    // Final coefficient vector at every fitted slice (knot interpolation),
    // for error measurement.
    std::vector<std::vector<double>> final_coeffs;
};

// PCA + knot decimation for one lobe at fixed M (eigenloft_fit.h).
// coeffs_high holds EFD coefficients at harmonics_high; only the first
// 2+4*harmonics entries are used.
LobeFit fit_lobe(const std::vector<double>& ys,
                 const std::vector<std::vector<double>>& coeffs_high,
                 int harmonics, const FormulaWireframeParams& params) {
    const int dim = 2 + 4 * harmonics;
    const std::size_t n = ys.size();
    LobeFit fit;
    fit.harmonics = harmonics;
    fit.mean.assign(static_cast<std::size_t>(dim), 0);
    for (const auto& coeff : coeffs_high)
        for (int i = 0; i < dim; ++i) fit.mean[static_cast<std::size_t>(i)] += coeff[static_cast<std::size_t>(i)];
    for (double& v : fit.mean) v /= static_cast<double>(n);
    // Centred coefficient matrix.
    std::vector<std::vector<double>> xc(n, std::vector<double>(static_cast<std::size_t>(dim)));
    for (std::size_t r = 0; r < n; ++r)
        for (int i = 0; i < dim; ++i)
            xc[r][static_cast<std::size_t>(i)] = coeffs_high[r][static_cast<std::size_t>(i)]
                - fit.mean[static_cast<std::size_t>(i)];

    std::vector<std::vector<double>> weights(n);  // [slice][mode]
    if (n >= 2 && params.max_modes > 0) {
        // Covariance (unnormalized; scale does not affect the modes).
        std::vector<double> cov(static_cast<std::size_t>(dim * dim), 0);
        for (const auto& row : xc)
            for (int i = 0; i < dim; ++i)
                for (int j = i; j < dim; ++j)
                    cov[static_cast<std::size_t>(i * dim + j)]
                        += row[static_cast<std::size_t>(i)] * row[static_cast<std::size_t>(j)];
        for (int i = 0; i < dim; ++i)
            for (int j = i + 1; j < dim; ++j)
                cov[static_cast<std::size_t>(j * dim + i)]
                    = cov[static_cast<std::size_t>(i * dim + j)];
        std::vector<double> values;
        std::vector<std::vector<double>> vectors;
        jacobi_eigen(cov, dim, values, vectors);
        const int cand_count = std::min(params.max_modes, dim);
        // Weights for every candidate mode, then choose K by measured
        // residual deviation (not variance ratio): the smallest K whose
        // worst-slice residual is within shapeTol.
        std::vector<std::vector<double>> w_all(
            n, std::vector<double>(static_cast<std::size_t>(cand_count), 0));
        for (std::size_t r = 0; r < n; ++r)
            for (int k = 0; k < cand_count; ++k) {
                double sum = 0;
                for (int i = 0; i < dim; ++i)
                    sum += xc[r][static_cast<std::size_t>(i)]
                         * vectors[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)];
                w_all[r][static_cast<std::size_t>(k)] = sum;
            }
        auto max_residual_norm = [&](const std::vector<std::vector<double>>& resid) {
            double worst = 0;
            for (const auto& row : resid)
                worst = std::max(worst, weighted_norm(row.data(), dim));
            return worst;
        };
        int chosen = cand_count;
        bool within = false;
        std::vector<std::vector<double>> resid = xc;
        for (int k = 0; k < cand_count; ++k) {
            for (std::size_t r = 0; r < n; ++r)
                for (int i = 0; i < dim; ++i)
                    resid[r][static_cast<std::size_t>(i)]
                        -= w_all[r][static_cast<std::size_t>(k)]
                         * vectors[static_cast<std::size_t>(k)][static_cast<std::size_t>(i)];
            if (max_residual_norm(resid) <= params.shape_tol_m) {
                chosen = k + 1;
                within = true;
                break;
            }
        }
        if (!within) fit.capped = max_residual_norm(resid) > params.shape_tol_m;
        if (max_residual_norm(xc) <= params.shape_tol_m) {
            chosen = 0;
            fit.capped = false;
        }
        fit.modes.assign(vectors.begin(), vectors.begin() + chosen);
        for (std::size_t r = 0; r < n; ++r)
            weights[r].assign(w_all[r].begin(), w_all[r].begin() + chosen);
    } else {
        for (auto& row : weights) row.clear();
    }

    std::vector<std::size_t> knot_idx;
    if (!fit.modes.empty()) {
        const std::size_t modes = fit.modes.size();
        std::vector<std::vector<double>> gram(modes, std::vector<double>(modes, 0));
        for (std::size_t a = 0; a < modes; ++a)
            for (std::size_t b = 0; b < modes; ++b) {
                double sum = 0;
                for (int i = 0; i < dim; ++i) {
                    const double d = i < 2 ? 1.0 : 0.5;
                    sum += fit.modes[a][static_cast<std::size_t>(i)] * d
                         * fit.modes[b][static_cast<std::size_t>(i)];
                }
                gram[a][b] = sum;
            }
        knot_idx = decimate_knots(ys, weights, gram, params.knot_tol_m);
    } else if (n > 1) {
        knot_idx = {0, n - 1};
    } else {
        knot_idx = {0};
    }
    for (const std::size_t idx : knot_idx) {
        fit.knot_ys.push_back(ys[idx]);
        fit.knot_w.push_back(weights[idx]);
    }
    // Final coefficients at the fitted slices (linear knot interpolation).
    fit.final_coeffs.assign(n, fit.mean);
    if (!fit.modes.empty()) {
        const std::size_t modes = fit.modes.size();
        for (std::size_t r = 0; r < n; ++r) {
            std::vector<double> w(modes, 0);
            for (std::size_t k = 0; k < modes; ++k) {
                // np.interp equivalent (clamped at the ends).
                if (ys[r] <= fit.knot_ys.front()) {
                    w[k] = fit.knot_w.front()[k];
                } else if (ys[r] >= fit.knot_ys.back()) {
                    w[k] = fit.knot_w.back()[k];
                } else {
                    std::size_t hi = 1;
                    while (fit.knot_ys[hi] < ys[r]) ++hi;
                    const double frac = (ys[r] - fit.knot_ys[hi - 1])
                        / (fit.knot_ys[hi] - fit.knot_ys[hi - 1]);
                    w[k] = fit.knot_w[hi - 1][k]
                         + frac * (fit.knot_w[hi][k] - fit.knot_w[hi - 1][k]);
                }
            }
            for (std::size_t k = 0; k < modes; ++k)
                for (int i = 0; i < dim; ++i)
                    fit.final_coeffs[r][static_cast<std::size_t>(i)]
                        += w[k] * fit.modes[k][static_cast<std::size_t>(i)];
        }
    }
    fit.params = static_cast<std::size_t>(dim)
        + fit.modes.size() * static_cast<std::size_t>(dim)
        + knot_idx.size() * (1 + fit.modes.size());
    return fit;
}

std::vector<double> lobe_coeff_at(const LobeFit& fit, double y) {
    std::vector<double> coeff = fit.mean;
    if (fit.modes.empty()) return coeff;
    const std::size_t modes = fit.modes.size();
    for (std::size_t k = 0; k < modes; ++k) {
        double w;
        if (y <= fit.knot_ys.front()) {
            w = fit.knot_w.front()[k];
        } else if (y >= fit.knot_ys.back()) {
            w = fit.knot_w.back()[k];
        } else {
            std::size_t hi = 1;
            while (fit.knot_ys[hi] < y) ++hi;
            const double frac = (y - fit.knot_ys[hi - 1])
                / (fit.knot_ys[hi] - fit.knot_ys[hi - 1]);
            w = fit.knot_w[hi - 1][k] + frac * (fit.knot_w[hi][k] - fit.knot_w[hi - 1][k]);
        }
        for (std::size_t i = 0; i < coeff.size(); ++i) coeff[i] += w * fit.modes[k][i];
    }
    return coeff;
}

struct PreparedLobe {
    std::vector<double> ys;
    std::vector<std::vector<Vec2>> pts;              // resampled contours
    std::vector<std::vector<double>> coeffs_high;    // EFD at harmonics_high
};

} // namespace

FormulaWireframe build_formula_wireframe(const PreviewScene& scene,
                                         const FormulaWireframeParams& params_in) {
    const auto started = std::chrono::steady_clock::now();
    FormulaWireframeParams params = params_in;
    if (!(params.dy_m > 0)) params.dy_m = 0.003;
    params.samples = std::max(params.samples, 8);
    params.harmonics = std::max(params.harmonics, 1);
    params.harmonics_high = std::max(params.harmonics_high, params.harmonics);
    params.max_modes = std::max(params.max_modes, 0);
    params.phase_lines = std::clamp(params.phase_lines, 1, params.samples);
    params.track_min_slices = std::max(params.track_min_slices, 1);

    FormulaWireframe result;
    FormulaWireframeStats& stats = result.stats;
    stats.dy_m = params.dy_m;
    stats.part_count = scene.draws.size();
    // Normalized -> metres. model_height is the real height the scene was
    // normalized by; a degenerate value falls back to treating the
    // normalized space as metres.
    const double scale = scene.model_height > 1e-6f
        ? static_cast<double>(scene.model_height) : 1.0;
    const int phase_step = std::max(params.samples / params.phase_lines, 1);

    double sq_sum = 0;
    std::size_t point_count = 0;

    for (const PreviewDraw& draw : scene.draws) {
        FormulaPartStats part;
        part.material = draw.material;
        const PreviewMaterial* material = nullptr;
        if (draw.material >= 0
            && static_cast<std::size_t>(draw.material) < scene.materials.size())
            material = &scene.materials[static_cast<std::size_t>(draw.material)];
        // Line colour when the part has one, else its base colour.
        float color[3] = {0.02f, 0.025f, 0.035f};
        if (material) {
            const float* src = material->has_line ? material->line : material->base;
            color[0] = src[0];
            color[1] = src[1];
            color[2] = src[2];
        }

        const std::size_t first = std::min<std::size_t>(draw.first, scene.vertices.size());
        const std::size_t count = std::min<std::size_t>(
            draw.count, scene.vertices.size() - first);
        std::vector<Tri> tris;
        tris.reserve(count / 3);
        for (std::size_t i = 0; i + 2 < count; i += 3) {
            Tri tri;
            for (int v = 0; v < 3; ++v)
                for (int axis = 0; axis < 3; ++axis)
                    tri.v[v][axis] = scene.vertices[first + i + v].position[axis] * scale;
            tris.push_back(tri);
        }

        ScanStats scan;
        const std::vector<Slice> slices =
            slice_part(tris, params.dy_m, params.close_gap_m, scan);
        std::size_t dropped_lobes = 0, dropped_contours = 0;
        const std::vector<Lobe> lobes = track_lobes(
            slices, scan.dy_eff > 0 ? scan.dy_eff : params.dy_m, params,
            dropped_lobes, dropped_contours);

        stats.slice_count += scan.slices;
        stats.closed_contours += scan.closed;
        stats.closed_by_gap += scan.closed_by_gap;
        stats.open_contours += scan.open;
        stats.discarded_tiny += scan.discarded_tiny;
        stats.branch_nodes += scan.branches;
        stats.dropped_lobes += dropped_lobes;
        stats.dropped_contours += dropped_contours;
        part.closed_contours = scan.closed;
        part.open_contours = scan.open;
        const double total_length = scan.open_length + scan.closed_length;
        part.open_length_fraction = total_length > 0
            ? scan.open_length / total_length : 0;

        // Prepare lobes: phase alignment, resample, EFD at harmonics_high
        // (truncated per lobe below; adaptive raise reads the tail).
        std::vector<PreparedLobe> stack;
        for (const Lobe& lobe : lobes) {
            PreparedLobe prepared;
            bool ok = true;
            for (const LobeItem& item : lobe) {
                bool fallback = false;
                std::vector<Vec2> pts = align_and_resample(
                    item.contour->poly, item.contour->centroid, params.samples,
                    fallback);
                if (fallback) ++stats.align_fallbacks;
                if (pts.empty()) { ok = false; break; }
                prepared.ys.push_back(item.y);
                prepared.coeffs_high.push_back(
                    efd_coeffs(pts, params.harmonics_high));
                prepared.pts.push_back(std::move(pts));
            }
            if (ok) stack.push_back(std::move(prepared));
        }

        double part_sq = 0;
        std::size_t part_points = 0;
        double part_max = 0;
        while (!stack.empty()) {
            PreparedLobe lobe = std::move(stack.back());
            stack.pop_back();
            // Adaptive M (eigenloft_fit.h): raise to harmonics_high when
            // the truncation tail at the base M deviates over tolerance.
            int harmonics = params.harmonics;
            if (params.harmonics_high > params.harmonics) {
                const int base_dim = 2 + 4 * params.harmonics;
                const int high_dim = 2 + 4 * params.harmonics_high;
                double worst_tail = 0;
                std::vector<double> tail(static_cast<std::size_t>(high_dim));
                for (const auto& coeff : lobe.coeffs_high) {
                    std::fill(tail.begin(), tail.end(), 0.0);
                    for (int i = base_dim; i < high_dim; ++i)
                        tail[static_cast<std::size_t>(i)] = coeff[static_cast<std::size_t>(i)];
                    worst_tail = std::max(worst_tail, weighted_norm(tail.data(), high_dim));
                }
                if (worst_tail > params.efd_rms_tol_m) {
                    harmonics = params.harmonics_high;
                    ++stats.raised_lobes;
                }
            }
            LobeFit fit = fit_lobe(lobe.ys, lobe.coeffs_high, harmonics, params);
            // A lobe that cannot fold within shapeTol at max_modes is split
            // in y and refitted; the halves share the boundary contour so
            // their y ranges touch (eigenloft_fit.h lobesSplit).
            if (fit.capped && lobe.ys.size() >= 8) {
                const std::size_t mid = lobe.ys.size() / 2;
                for (int half = 0; half < 2; ++half) {
                    const std::size_t lo = half == 0 ? 0 : mid;
                    const std::size_t hi = half == 0 ? mid + 1 : lobe.ys.size();
                    PreparedLobe sub;
                    sub.ys.assign(lobe.ys.begin() + static_cast<long>(lo),
                                  lobe.ys.begin() + static_cast<long>(hi));
                    sub.pts.assign(lobe.pts.begin() + static_cast<long>(lo),
                                   lobe.pts.begin() + static_cast<long>(hi));
                    sub.coeffs_high.assign(
                        lobe.coeffs_high.begin() + static_cast<long>(lo),
                        lobe.coeffs_high.begin() + static_cast<long>(hi));
                    stack.push_back(std::move(sub));
                }
                ++stats.lobe_splits;
                continue;
            }

            // Fit error at the fitted slices (phase correspondence).
            for (std::size_t r = 0; r < lobe.ys.size(); ++r) {
                const std::vector<Vec2> recon = recon_contour(
                    fit.final_coeffs[r], harmonics, params.samples);
                for (int s = 0; s < params.samples; ++s) {
                    const double err = norm(sub(
                        recon[static_cast<std::size_t>(s)],
                        lobe.pts[r][static_cast<std::size_t>(s)]));
                    part_sq += err * err;
                    ++part_points;
                    part_max = std::max(part_max, err);
                }
            }

            // Wireframe: rings at knot heights + longitudinal phase lines,
            // reconstructed from the formula only (loft_lobe.h rings).
            std::vector<std::vector<std::array<float, 3>>> rings;
            rings.reserve(fit.knot_ys.size());
            for (const double y : fit.knot_ys) {
                const std::vector<Vec2> pts2 = recon_contour(
                    lobe_coeff_at(fit, y), harmonics, params.samples);
                std::vector<std::array<float, 3>> ring;
                ring.reserve(pts2.size());
                for (const Vec2 p : pts2)
                    ring.push_back({static_cast<float>(p[0] / scale),
                                    static_cast<float>(y / scale),
                                    static_cast<float>(p[1] / scale)});
                rings.push_back(std::move(ring));
            }
            auto push_segment = [&](const std::array<float, 3>& a,
                                    const std::array<float, 3>& b) {
                for (const auto* p : {&a, &b}) {
                    FormulaLineVertex vertex;
                    vertex.position[0] = (*p)[0];
                    vertex.position[1] = (*p)[1];
                    vertex.position[2] = (*p)[2];
                    vertex.color[0] = color[0];
                    vertex.color[1] = color[1];
                    vertex.color[2] = color[2];
                    result.vertices.push_back(vertex);
                }
            };
            for (const auto& ring : rings) {
                for (std::size_t s = 0; s < ring.size(); ++s)
                    push_segment(ring[s], ring[(s + 1) % ring.size()]);
                stats.ring_segments += ring.size();
            }
            for (std::size_t r = 0; r + 1 < rings.size(); ++r) {
                for (int s = 0; s < params.samples; s += phase_step) {
                    push_segment(rings[r][static_cast<std::size_t>(s)],
                                 rings[r + 1][static_cast<std::size_t>(s)]);
                    ++stats.longitudinal_segments;
                }
            }

            part.parameter_count += fit.params;
            part.lobe_count += 1;
            part.knot_count += fit.knot_ys.size();
            stats.lobe_count += 1;
            stats.knot_count += fit.knot_ys.size();
        }

        part.contour_rms_m = part_points > 0
            ? std::sqrt(part_sq / static_cast<double>(part_points)) : 0;
        part.contour_max_m = part_max;
        sq_sum += part_sq;
        point_count += part_points;
        stats.contour_max_m = std::max(stats.contour_max_m, part_max);
        if (part.lobe_count > 0) ++stats.parts_with_lobes;
        // One RGB colour per part, counted for every part examined (the
        // prototype's accounting), present in the formula or not.
        part.parameter_count += 3;
        stats.parameter_count += part.parameter_count;
        stats.parts.push_back(part);
    }

    stats.segment_count = stats.ring_segments + stats.longitudinal_segments;
    stats.parameter_bytes_f32 = stats.parameter_count * 4;
    stats.contour_rms_m = point_count > 0
        ? std::sqrt(sq_sum / static_cast<double>(point_count)) : 0;
    stats.generation_seconds = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - started).count();
    return result;
}

} // namespace ergo::studio::plugins::asset_import
