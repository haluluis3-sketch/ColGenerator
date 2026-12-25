#include <cassert>
#include <cmath>

#include "colgen/geometry_reconstruction.hpp"
#include "colgen/structural_analysis.hpp"

namespace {

colgen::CanonicalGeometry make_doorway_annulus() {
    colgen::CanonicalGeometry geometry{};
    geometry.model_name = "doorway_annulus";
    geometry.geometry_kind = colgen::GeometryKind::StandardGeometry;
    // A planar wall patch with a rectangular interior aperture. The inner
    // boundary is a true closed loop; the outer loop is not an opening.
    geometry.vertices = {
        {-0.5, 0.0, 0.0}, {1.5, 0.0, 0.0},
        {1.5, 0.0, 2.6}, {-0.5, 0.0, 2.6},
        {0.0, 0.0, 0.2}, {1.0, 0.0, 0.2},
        {1.0, 0.0, 2.2}, {0.0, 0.0, 2.2}
    };
    geometry.triangles = {
        {0, 1, 5}, {0, 5, 4},
        {1, 2, 6}, {1, 6, 5},
        {2, 3, 7}, {2, 7, 6},
        {3, 0, 4}, {3, 4, 7}
    };
    geometry.triangle_component_ids.assign(geometry.triangles.size(), 0u);
    return geometry;
}

colgen::CanonicalGeometry reconstruct_doorway() {
    const auto reconstruction =
        colgen::geom::reconstruct_geometry(make_doorway_annulus());
    assert(reconstruction.reconstructed_ok);
    return reconstruction.geometry;
}

void test_detects_nested_opening_with_deterministic_id_and_clearance() {
    const auto geometry = reconstruct_doorway();
    const auto first = colgen::spatial::analyze_structural_geometry(geometry);
    const auto second = colgen::spatial::analyze_structural_geometry(geometry);

    assert(first.ok);
    assert(second.ok);
    assert(first.protected_regions.size() == 1u);
    assert(second.protected_regions.size() == 1u);

    const auto& opening = first.protected_regions.front();
    assert(opening.feature_id == "NS_0001");
    assert(opening.kind == colgen::spatial::NegativeSpaceKind::DoorOpeningCandidate);
    assert(opening.is_ambiguous);
    assert(opening.inference_confidence > 0.0);
    assert(opening.inference_confidence < 1.0);
    assert(!opening.uncertainty_note.empty());
    assert(opening.boundary_edge_count == 4u);
    assert(opening.boundary_vertices.size() == 4u);
    assert(opening.min_clearance > 0.9);
    assert(opening.min_clearance < 1.1);
    assert(std::fabs(opening.centroid.x - 0.5) < 1e-6);
    assert(std::fabs(opening.centroid.z - 1.2) < 1e-6);

    assert(second.protected_regions.front().feature_id == opening.feature_id);
    assert(second.protected_regions.front().boundary_edge_count ==
           opening.boundary_edge_count);
    assert(first.diagnostics.level ==
           colgen::ValidationLevel::L3_StructuralPreservation);
    assert(!first.functional_inferences.empty());
}

void test_box_and_sphere_cannot_occupy_opening() {
    const auto analysis =
        colgen::spatial::analyze_structural_geometry(reconstruct_doorway());
    assert(analysis.ok && analysis.protected_regions.size() == 1u);

    colgen::col::ColModel blocked{};
    blocked.boxes.push_back({
        {-0.1f, -0.1f, 0.1f},
        {1.1f, 0.1f, 2.3f},
        {0u, 0u, 0u, 0u}
    });
    const auto box_result =
        colgen::spatial::validate_collision_against_negative_space(
            analysis.protected_regions, blocked);
    assert(!box_result.passed);
    assert(box_result.violations.size() == 1u);
    assert(box_result.violations.front().blocking_primitive_type == "BOX");
    assert(box_result.diagnostics.status == colgen::ValidationStatus::Invalid);

    colgen::col::ColModel sphere_blocked{};
    sphere_blocked.spheres.push_back({
        {0.5f, 0.0f, 1.2f}, 0.4f, {0u, 0u, 0u, 0u}
    });
    const auto sphere_result =
        colgen::spatial::validate_collision_against_negative_space(
            analysis.protected_regions, sphere_blocked);
    assert(!sphere_result.passed);
    assert(sphere_result.violations.front().blocking_primitive_type == "SPHERE");
}

void test_collision_face_crossing_opening_is_rejected() {
    const auto analysis =
        colgen::spatial::analyze_structural_geometry(reconstruct_doorway());
    assert(analysis.ok && analysis.protected_regions.size() == 1u);

    colgen::col::ColModel blocked{};
    blocked.vertices = {
        {0.0, 0.0, 0.2},
        {1.0, 0.0, 0.2},
        {0.5, 0.0, 2.2}
    };
    blocked.faces.push_back({0u, 1u, 2u, {0u, 0u, 0u, 0u}});

    const auto result =
        colgen::spatial::validate_collision_against_negative_space(
            analysis.protected_regions, blocked);
    assert(!result.passed);
    assert(result.violations.size() == 1u);
    assert(result.violations.front().blocking_primitive_type == "FACE");
}

void test_open_collision_model_passes_and_invalid_input_fails() {
    const auto analysis =
        colgen::spatial::analyze_structural_geometry(reconstruct_doorway());
    assert(analysis.ok && analysis.protected_regions.size() == 1u);

    const colgen::col::ColModel empty_collision{};
    const auto open_result =
        colgen::spatial::validate_collision_against_negative_space(
            analysis.protected_regions, empty_collision);
    assert(open_result.passed);
    assert(open_result.violations.empty());

    auto invalid_geometry = make_doorway_annulus();
    invalid_geometry.triangles.front().i0 = 9999u;
    const auto invalid_analysis =
        colgen::spatial::analyze_structural_geometry(invalid_geometry);
    assert(!invalid_analysis.ok);
    assert(invalid_analysis.diagnostics.status ==
           colgen::ValidationStatus::Invalid);
}

}  // namespace

int main() {
    test_detects_nested_opening_with_deterministic_id_and_clearance();
    test_box_and_sphere_cannot_occupy_opening();
    test_collision_face_crossing_opening_is_rejected();
    test_open_collision_model_passes_and_invalid_input_fails();
    return 0;
}
