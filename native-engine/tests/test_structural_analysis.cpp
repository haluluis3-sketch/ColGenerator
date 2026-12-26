#include <cassert>
#include <cmath>

#include "colgen/basic_collision_generator.hpp"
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
    assert(opening.surface_component_ids.size() == 1u);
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
    assert(result.diagnostics.errors.front().technical_cause.find("index=0") != std::string::npos);
}

void test_identical_boundary_indices_are_scoped_by_geometry_owner() {
    auto input = make_doorway_annulus();
    const auto original_triangles = input.triangles;
    input.triangles.insert(
        input.triangles.end(), original_triangles.begin(), original_triangles.end());
    input.triangle_component_ids.assign(8U, 0U);
    input.triangle_component_ids.insert(input.triangle_component_ids.end(), 8U, 1U);

    const auto analysis = colgen::spatial::analyze_structural_geometry(input);
    assert(analysis.ok);
    assert(analysis.protected_regions.size() == 2U);
    const auto& first = analysis.protected_regions[0].surface_component_ids;
    const auto& second = analysis.protected_regions[1].surface_component_ids;
    assert(first.size() == 1U && second.size() == 1U);
    assert(first[0] != second[0]);
}

void test_nested_disconnected_surfaces_are_not_inferred_as_apertures() {
    colgen::CanonicalGeometry input{};
    input.model_name = "nested_disconnected_surfaces";
    input.geometry_kind = colgen::GeometryKind::StandardGeometry;
    input.vertices = {
        {-2.0, 0.0, -2.0}, {2.0, 0.0, -2.0},
        {2.0, 0.0, 2.0}, {-2.0, 0.0, 2.0},
        {-1.0, 0.0, -1.0}, {1.0, 0.0, -1.0},
        {1.0, 0.0, 1.0}, {-1.0, 0.0, 1.0}
    };
    input.triangles = {
        {0u, 1u, 2u}, {0u, 2u, 3u},
        {4u, 5u, 6u}, {4u, 6u, 7u}
    };
    input.triangle_component_ids.assign(input.triangles.size(), 0u);
    const auto reconstruction = colgen::geom::reconstruct_geometry(input);
    assert(reconstruction.reconstructed_ok);
    const auto analysis =
        colgen::spatial::analyze_structural_geometry(reconstruction.geometry);
    assert(analysis.ok);
    assert(analysis.protected_regions.empty());
}

void test_opening_protection_is_scoped_to_owning_surface_component() {
    auto input = make_doorway_annulus();
    const std::uint32_t vertex_offset =
        static_cast<std::uint32_t>(input.vertices.size());
    input.vertices.insert(input.vertices.end(), {
        {4.0, -1.0, 0.0}, {6.0, -1.0, 0.0},
        {6.0,  1.0, 0.0}, {4.0,  1.0, 0.0},
        {4.0, -1.0, 2.0}, {6.0, -1.0, 2.0},
        {6.0,  1.0, 2.0}, {4.0,  1.0, 2.0}
    });
    const std::vector<colgen::TriangleIndices> closed_box{
        {0U,2U,1U}, {0U,3U,2U}, {4U,5U,6U}, {4U,6U,7U},
        {0U,1U,5U}, {0U,5U,4U}, {2U,3U,7U}, {2U,7U,6U},
        {0U,4U,7U}, {0U,7U,3U}, {1U,2U,6U}, {1U,6U,5U}
    };
    for (const auto& triangle : closed_box) {
        input.triangles.push_back({
            triangle.i0 + vertex_offset,
            triangle.i1 + vertex_offset,
            triangle.i2 + vertex_offset
        });
    }
    // Both shells share one source Geometry/Atomic owner but are edge-disconnected.
    input.triangle_component_ids.assign(input.triangles.size(), 0U);

    const auto reconstruction = colgen::geom::reconstruct_geometry(input);
    assert(reconstruction.reconstructed_ok);
    const auto generated =
        colgen::col_geom::generate_basic_collision(reconstruction.geometry);
    assert(generated.ok);
    assert(generated.structural_analysis.ok);
    assert(generated.structural_analysis.protected_regions.size() == 1U);
    assert(generated.structural_analysis.protected_regions.front().surface_component_ids.size() == 1U);
    assert(generated.structural_validation.passed);
    assert(generated.generated_faces == 8U);
    assert(generated.generated_boxes == 1U);
    assert(generated.generated_spheres == 0U);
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


void test_inference_categories_remain_candidates() {
    auto bridge_input = make_doorway_annulus();
    for (auto& point : bridge_input.vertices) {
        point.x *= 4.0;
        point.z *= 1.5;
    }
    const auto bridge_reconstruction =
        colgen::geom::reconstruct_geometry(bridge_input);
    assert(bridge_reconstruction.reconstructed_ok);
    const auto bridge_analysis =
        colgen::spatial::analyze_structural_geometry(bridge_reconstruction.geometry);
    assert(bridge_analysis.ok);
    assert(bridge_analysis.protected_regions.size() == 1u);
    assert(bridge_analysis.protected_regions.front().kind ==
           colgen::spatial::NegativeSpaceKind::BridgeUnderpassCandidate);
    assert(bridge_analysis.protected_regions.front().is_ambiguous);
    assert(!bridge_analysis.protected_regions.front().uncertainty_note.empty());

    auto cavity_input = make_doorway_annulus();
    for (auto& point : cavity_input.vertices) {
        point = {point.x, point.z, 0.0};
    }
    const auto cavity_reconstruction =
        colgen::geom::reconstruct_geometry(cavity_input);
    assert(cavity_reconstruction.reconstructed_ok);
    const auto cavity_analysis =
        colgen::spatial::analyze_structural_geometry(cavity_reconstruction.geometry);
    assert(cavity_analysis.ok);
    assert(cavity_analysis.protected_regions.size() == 1u);
    assert(cavity_analysis.protected_regions.front().kind ==
           colgen::spatial::NegativeSpaceKind::StructuralCavityCandidate);
}

void test_aligned_portals_are_tunnel_candidates_only() {
    auto combined = make_doorway_annulus();
    auto second = make_doorway_annulus();
    const auto vertex_offset = static_cast<std::uint32_t>(combined.vertices.size());
    for (auto& point : second.vertices) point.y += 3.5;
    combined.vertices.insert(
        combined.vertices.end(), second.vertices.begin(), second.vertices.end());
    for (auto triangle : second.triangles) {
        triangle.i0 += vertex_offset;
        triangle.i1 += vertex_offset;
        triangle.i2 += vertex_offset;
        combined.triangles.push_back(triangle);
    }
    combined.triangle_component_ids.assign(combined.triangles.size(), 0u);

    const auto reconstruction = colgen::geom::reconstruct_geometry(combined);
    assert(reconstruction.reconstructed_ok);
    const auto analysis =
        colgen::spatial::analyze_structural_geometry(reconstruction.geometry);
    assert(analysis.ok);
    assert(analysis.protected_regions.size() == 2u);
    for (const auto& portal : analysis.protected_regions) {
        assert(portal.kind ==
               colgen::spatial::NegativeSpaceKind::TunnelPassageCandidate);
        assert(portal.is_ambiguous);
        assert(portal.inference_confidence < 1.0);
        assert(portal.uncertainty_note.find("continuity") != std::string::npos);
    }
}

void test_face_probe_margin_is_respected() {
    const auto analysis =
        colgen::spatial::analyze_structural_geometry(reconstruct_doorway());
    assert(analysis.ok && analysis.protected_regions.size() == 1u);

    colgen::spatial::StructuralAnalysisConfig config{};
    config.clearance_probe_margin = 0.05;

    colgen::col::ColModel near_face{};
    near_face.vertices = {
        {0.0, 0.03, 0.2},
        {1.0, 0.03, 0.2},
        {0.5, 0.03, 2.2}
    };
    near_face.faces.push_back({0u, 1u, 2u, {0u, 0u, 0u, 0u}});
    const auto near_result =
        colgen::spatial::validate_collision_against_negative_space(
            analysis.protected_regions, near_face, config);
    assert(!near_result.passed);
    assert(near_result.violations.size() == 1u);
    assert(near_result.violations.front().blocking_primitive_type == "FACE");

    colgen::col::ColModel outside_margin{};
    outside_margin.vertices = {
        {0.0, 0.08, 0.2},
        {1.0, 0.08, 0.2},
        {0.5, 0.08, 2.2}
    };
    outside_margin.faces.push_back({0u, 1u, 2u, {0u, 0u, 0u, 0u}});
    const auto outside_result =
        colgen::spatial::validate_collision_against_negative_space(
            analysis.protected_regions, outside_margin, config);
    assert(outside_result.passed);
    assert(outside_result.violations.empty());
}

void test_basic_collision_generator_enforces_detected_opening() {
    const auto reconstruction =
        colgen::geom::reconstruct_geometry(make_doorway_annulus());
    assert(reconstruction.reconstructed_ok);

    const auto generated =
        colgen::col_geom::generate_basic_collision(reconstruction.geometry);
    assert(generated.ok);
    assert(generated.structural_analysis.ok);
    assert(generated.structural_analysis.protected_regions.size() == 1u);
    assert(generated.structural_validation.passed);
    assert(generated.generated_faces ==
           reconstruction.geometry.triangles.size());
}

}  // namespace

int main() {
    test_detects_nested_opening_with_deterministic_id_and_clearance();
    test_inference_categories_remain_candidates();
    test_aligned_portals_are_tunnel_candidates_only();
    test_box_and_sphere_cannot_occupy_opening();
    test_collision_face_crossing_opening_is_rejected();
    test_face_probe_margin_is_respected();
    test_nested_disconnected_surfaces_are_not_inferred_as_apertures();
    test_identical_boundary_indices_are_scoped_by_geometry_owner();
    test_basic_collision_generator_enforces_detected_opening();
    test_opening_protection_is_scoped_to_owning_surface_component();
    test_open_collision_model_passes_and_invalid_input_fails();
    return 0;
}
