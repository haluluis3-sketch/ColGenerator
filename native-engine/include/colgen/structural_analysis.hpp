#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "colgen/canonical_geometry.hpp"
#include "colgen/col_codec.hpp"
#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

namespace colgen::spatial {

enum class NegativeSpaceKind : std::uint8_t {
    UnknownOpening = 0,
    DoorOpeningCandidate,
    TunnelPassageCandidate,
    BridgeUnderpassCandidate,
    StructuralCavityCandidate
};

struct NegativeSpaceFeature {
    std::string feature_id;
    NegativeSpaceKind kind = NegativeSpaceKind::UnknownOpening;
    Aabb3d bounds{};
    Vec3d centroid{};
    Vec3d plane_normal{};
    double min_clearance = 0.0;
    double span_x = 0.0;
    double span_y = 0.0;
    double span_z = 0.0;
    double projected_area = 0.0;
    std::uint32_t boundary_edge_count = 0;
    // Owner IDs preserve Geometry/Atomic provenance; surface IDs identify the
    // actual edge-connected triangle shell and can be matched to collision buckets.
    std::vector<std::uint32_t> connected_component_ids;
    std::vector<std::uint32_t> surface_component_ids;
    // Ordered world-space vertices preserve the aperture polygon for collision tests.
    std::vector<Vec3d> boundary_vertices;
    bool is_ambiguous = true;
    double inference_confidence = 0.0;
    std::string factual_summary;
    std::string uncertainty_note;
    ValidationStatus validation_status = ValidationStatus::Valid;
};

struct NegativeSpaceViolation {
    std::string feature_id;
    std::string blocking_primitive_type;
    std::uint32_t blocking_primitive_index = 0;
    std::string reason;
};

struct StructuralAnalysisConfig {
    double min_opening_clearance = 0.25;
    double door_min_height = 1.4;
    double door_max_height = 3.6;
    double door_min_width = 0.5;
    double underpass_min_height = 2.0;
    double underpass_min_span = 3.0;
    double clearance_probe_margin = 0.05;
    double loop_planarity_tolerance = 0.02;
};

struct StructuralAnalysisResult {
    bool ok = false;
    std::vector<NegativeSpaceFeature> protected_regions;
    std::vector<GeometricFact> geometric_facts;
    std::vector<FunctionalInference> functional_inferences;
    DiagnosticLog diagnostics{};
};

struct NegativeSpaceValidationResult {
    bool passed = false;
    std::vector<NegativeSpaceViolation> violations;
    DiagnosticLog diagnostics{};
};

StructuralAnalysisResult analyze_structural_geometry(
    const CanonicalGeometry& geometry,
    const StructuralAnalysisConfig& config = {}
);

NegativeSpaceValidationResult validate_collision_against_negative_space(
    const std::vector<NegativeSpaceFeature>& protected_regions,
    const col::ColModel& collision_model,
    const StructuralAnalysisConfig& config = {}
);

}  // namespace colgen::spatial
