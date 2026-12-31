#pragma once

#include "preview_scene.h"

#include <cstddef>
#include <vector>

namespace ergo::studio::plugins::asset_import {

// Formula wireframe (Eigenloft): a closed-form approximation of the preview
// mesh, drawn as line segments instead of triangles. Pure logic, no
// Pictor/GLFW dependency, so it builds and tests anywhere; preview_gpu.cpp
// uploads the segment vertices as they are.
//
// Method (per PreviewDraw, i.e. per glTF primitive/material part, in rest
// pose): horizontal slices -> intersection contours -> lobe tracking across
// adjacent slices -> phase alignment (+x ray from the centroid, CCW) ->
// 64-point arc-length resample -> elliptic Fourier descriptors
// (Kuhl-Giardina analytic integrals, M=10 raised to 16 per lobe when the
// truncation tail exceeds the tolerance) -> PCA over the coefficient
// vectors (K<=6 modes, stopped by measured contour deviation) ->
// Douglas-Peucker knot decimation of the weight curves w(y). The wireframe
// is the knot-height rings plus longitudinal lines at fixed phase samples,
// reconstructed from the formula only.
//
// Figmentum reference (include/figmentum/fit/*.h; the prototype this was
// ported from measured banko_v5/suihime_v5 at the defaults below):
//   slice_scan.h    scanMesh: half-cell slice offset, min 4 slices per
//                   part, endpoint chaining eps=1e-5 m, close gap 2 mm.
//                   Triangles are bucketed by the slice planes they
//                   straddle (y-range bucketing), never slices x triangles.
//   lobe_track.h    greedy centroid matching with distance/area gates;
//                   splits/merges start/end lobes. DEVIATION: the gates are
//                   the loosened full-body variant (floor 8 mm, dy x2,
//                   radius factor 0.75, area ratio 3, min 2 slices), not
//                   Figmentum's face defaults (5 mm / 0.5 / 2 / 3 at
//                   dy~1 mm), which dropped 5.8% of closed contours at
//                   dy=3 mm full-body. cutAtBranch is not ported.
//   efd.h           alignContourStart (+x ray origin, CCW), resampleClosed
//                   (64 points), Kuhl-Giardina coefficients, Parseval
//                   weighted-norm contour deviation. simplifyContour is
//                   not ported (the 64-point resample dominates it).
//   eigen_shape.h   pcaFit (here: covariance + Jacobi eigendecomposition,
//                   same modes/weights as the SVD form) and decimateCurve
//                   (Douglas-Peucker with the Parseval metric).
//   eigenloft_fit.h orchestration: adaptive M raise, K chosen by measured
//                   shapeTol deviation (not variance ratio), capped lobes
//                   split in y with a shared boundary contour.
//                   DEVIATION: the centroid (dc) stays folded into the PCA
//                   coefficient vector instead of Figmentum LobeShape's
//                   separate centroid WeightCurve, so parameter counts are
//                   the prototype's, not LobeShape::paramCount()'s.
//   loft_lod.h      not ported (no stored-form LOD truncation yet).
//   open_shell.h / ribbon_fit.h / flow_lines.h
//                   NOT ported. Open contours whose endpoint gap is
//                   <= close_gap_m are closed and adopted; every other
//                   open contour is excluded from the formula and counted
//                   in the stats. Line-art parts (skirtline, lens, gold
//                   rings, ...) therefore disappear in this mode; that is
//                   a known limitation, surfaced via the per-part stats,
//                   not silently patched over.
//
// Units: PreviewScene is normalized (feet y=0, head y=1) with
// model_height in metres. All fitting runs in metres (normalized x
// model_height) so the tolerances below are real-world sizes; the returned
// segment vertices are back in normalized space, ready for the same MVP /
// pose deformation as the mesh. Parameter counts follow the prototype:
// per lobe dim + K*dim + knots*(1+K) reals (dim = 2+4M), plus 3 reals of
// colour per part; bytes are float32.

struct FormulaWireframeParams {
    double dy_m = 0.003;           // slice spacing (3 mm)
    int samples = 64;              // contour resample points (kEfdSamples)
    int harmonics = 10;            // base EFD harmonics M
    int harmonics_high = 16;       // adaptive raise ceiling
    double efd_rms_tol_m = 0.001;  // tail deviation that triggers the raise
    int max_modes = 6;             // PCA modes Kmax
    double shape_tol_m = 0.001;    // contour deviation budget for K
    double knot_tol_m = 0.001;     // contour deviation budget for knots
    double close_gap_m = 0.002;    // open contours closed iff gap <= this
    int phase_lines = 8;           // longitudinal lines per lobe
    // Lobe tracking gates (loosened full-body variant, see above).
    int track_min_slices = 2;
    double track_gate_floor_m = 0.008;
    double track_gate_dy_factor = 2.0;
    double track_radius_factor = 0.75;
    double track_area_ratio = 3.0;
};

// One line-segment endpoint: normalized model space + linear RGB (the
// part's line colour when it has one, else its base colour). Segments are
// consecutive vertex pairs (VK_PRIMITIVE_TOPOLOGY_LINE_LIST order).
struct FormulaLineVertex {
    float position[3] = {};
    float color[3] = {};
};

struct FormulaPartStats {
    int material = 0;              // PreviewScene::materials index
    std::size_t parameter_count = 0;
    std::size_t lobe_count = 0;
    std::size_t knot_count = 0;
    std::size_t closed_contours = 0;  // adopted into lobes (pre-tracking)
    std::size_t open_contours = 0;    // excluded (gap > close_gap_m)
    double open_length_fraction = 0;  // open / (open + closed) by length
    double contour_rms_m = 0;         // fit-slice phase-correspondence RMS
    double contour_max_m = 0;
};

struct FormulaWireframeStats {
    std::size_t parameter_count = 0;        // reals, colour included
    std::size_t parameter_bytes_f32 = 0;    // parameter_count * 4
    std::size_t segment_count = 0;
    std::size_t ring_segments = 0;
    std::size_t longitudinal_segments = 0;
    std::size_t lobe_count = 0;
    std::size_t knot_count = 0;
    std::size_t part_count = 0;             // draws examined
    std::size_t parts_with_lobes = 0;       // parts present in the formula
    std::size_t slice_count = 0;
    std::size_t closed_contours = 0;
    std::size_t closed_by_gap = 0;          // open contours closed by gap
    std::size_t open_contours = 0;          // excluded open contours
    std::size_t discarded_tiny = 0;         // contours below size floor
    std::size_t dropped_lobes = 0;          // tracks shorter than min slices
    std::size_t dropped_contours = 0;
    std::size_t branch_nodes = 0;           // chaining nodes with degree > 2
    std::size_t align_fallbacks = 0;        // phase alignment fell back
    std::size_t lobe_splits = 0;            // capped lobes split in y
    std::size_t raised_lobes = 0;           // lobes raised to harmonics_high
    double contour_rms_m = 0;               // over fitted slices, metres
    double contour_max_m = 0;
    double dy_m = 0;                        // slice spacing used
    double generation_seconds = 0;
    std::vector<FormulaPartStats> parts;
};

struct FormulaWireframe {
    std::vector<FormulaLineVertex> vertices;  // segment endpoint pairs
    FormulaWireframeStats stats;
};

// Build the formula wireframe for a scene. Deterministic; safe on empty or
// degenerate scenes (returns no segments and zeroed stats). Cost is roughly
// proportional to slice-triangle incidences; callers cache per scene
// revision (preview_gpu.cpp does) instead of rebuilding per frame.
FormulaWireframe build_formula_wireframe(
    const PreviewScene& scene,
    const FormulaWireframeParams& params = FormulaWireframeParams{});

} // namespace ergo::studio::plugins::asset_import
