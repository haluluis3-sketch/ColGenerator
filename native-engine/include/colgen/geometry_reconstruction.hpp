#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "colgen/canonical_geometry.hpp"
#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

namespace colgen::geom {

struct ReconstructionConfig {
    // Zero means exact-position welding only; approximate welding is explicit opt-in.
    double duplicate_vertex_epsilon = 0.0;
    double zero_area_epsilon = 1e-12;
    double planar_normal_dot_threshold = 0.995;
    double horizontal_normal_z_min = 0.95;
    bool sort_canonical = true;
};

struct SurfaceOrientationIssue {
    std::uint32_t triangle_index = 0;
    std::uint32_t edge_a = 0;
    std::uint32_t edge_b = 0;
    double normal_dot = 0.0;
    std::string issue;
};

struct GeometryReconstructionResult {
    bool reconstructed_ok = false;
    CanonicalGeometry geometry{};
    DiagnosticLog diagnostics{};
    std::uint32_t valid_triangle_count = 0;
    std::uint32_t degenerate_triangle_count = 0;
    std::uint32_t zero_area_triangle_count = 0;
    std::uint32_t invalid_index_triangle_count = 0;
    std::uint32_t duplicate_vertex_count = 0;
    std::uint32_t seam_protected_vertex_count = 0;
    std::uint32_t boundary_edge_count = 0;
    std::uint32_t non_manifold_edge_count = 0;
    std::uint32_t inverted_normal_triangle_count = 0;
    std::vector<SurfaceOrientationIssue> orientation_issues;
};

GeometryReconstructionResult reconstruct_geometry(
    const CanonicalGeometry& input,
    const ReconstructionConfig& config = {}
);

std::string compute_canonical_fingerprint_hex(const CanonicalGeometry& geometry);

}  // namespace colgen::geom
