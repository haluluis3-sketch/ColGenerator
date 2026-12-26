#include "colgen/geometry_lifecycle.hpp"

#include <cassert>
#include <string>

using namespace colgen;

namespace {

CanonicalGeometry fixture() {
    CanonicalGeometry geometry{};
    geometry.model_name = "lifecycle_fixture";
    geometry.geometry_kind = GeometryKind::StandardGeometry;
    geometry.validation_status = ValidationStatus::Valid;
    geometry.validation_level = ValidationLevel::L2_GeometricIntegrity;
    geometry.vertices = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
    geometry.normals = {{0, 0, 1}, {0, 0, 1}, {0, 0, 1}};
    geometry.triangles = {{0, 1, 2}};
    geometry.triangle_material_indices = {3};
    geometry.triangle_component_ids = {7};
    return geometry;
}

void test_source_is_immutable_and_working_is_independent() {
    const auto source = geometry::make_source_geometry(
        fixture(), geometry::SourceDescriptor{"fixture.dff", "external-sha256-if-known", 128, 0x1803ffffu});
    const auto original_fingerprint = source.content_fingerprint();
    auto working = geometry::make_working_geometry(source);

    working.geometry.vertices[0].x = 5.0;
    assert(source.geometry().vertices[0].x == 0.0);
    assert(source.content_fingerprint() == original_fingerprint);
    assert(working.source_id == source.source_id());
    assert(working.coordinate_space == geometry::CoordinateSpace::RenderWareGeometryLocal);
    assert(working.transform_state == geometry::TransformState::Unresolved);
}

void test_fingerprint_covers_normals_and_frame_transforms() {
    auto a = fixture();
    auto b = fixture();
    b.normals[0].z = 0.5;
    assert(geometry::compute_geometry_fingerprint(a) !=
           geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.frames.push_back(FrameNode{});
    b.frames[0].local_transform.m[12] = 2.0;
    assert(geometry::compute_geometry_fingerprint(a) !=
           geometry::compute_geometry_fingerprint(b));
}

void test_operation_history_is_linked_and_deterministic() {
    const auto source = geometry::make_source_geometry(fixture(), geometry::SourceDescriptor{});
    auto first = geometry::make_working_geometry(source);
    auto second = geometry::make_working_geometry(source);
    DiagnosticLog validation{};
    validation.status = ValidationStatus::Valid;
    validation.level = ValidationLevel::L2_GeometricIntegrity;

    auto output = first.geometry;
    output.vertices[0].x = 0.25;
    std::string error;
    assert(geometry::append_operation(first, geometry::OperationKind::Repair,
        "conservative_vertex_adjustment", "{\"distance\":0.25}", output, validation, &error));
    assert(geometry::append_operation(second, geometry::OperationKind::Repair,
        "conservative_vertex_adjustment", "{\"distance\":0.25}", output, validation));

    assert(first.operation_history.size() == 1);
    const auto& record = first.operation_history.front();
    assert(record.operation_id == second.operation_history.front().operation_id);
    assert(record.revision_before != record.revision_after);
    assert(record.input_fingerprint == source.content_fingerprint());
    assert(record.output_fingerprint == first.content_fingerprint);
    assert(first.revision_id == record.revision_after);
    assert(first.geometry.vertices[0].x == 0.25);
}

void test_operation_rejects_noncanonical_parameters_and_invalid_final_output() {
    const auto source = geometry::make_source_geometry(fixture(), geometry::SourceDescriptor{});
    auto working = geometry::make_working_geometry(source);
    DiagnosticLog validation{};
    std::string error;
    assert(!geometry::append_operation(working, geometry::OperationKind::Repair,
        "repair", "distance=0.1", working.geometry, validation, &error));
    assert(!error.empty());
    assert(!geometry::make_collision_geometry(working, ValidationStatus::Invalid,
        ValidationLevel::L4_NumericalAccuracy).has_value());
    assert(geometry::make_collision_geometry(working, ValidationStatus::Valid,
        ValidationLevel::L4_NumericalAccuracy).has_value());
}

}  // namespace

int main() {
    test_source_is_immutable_and_working_is_independent();
    test_fingerprint_covers_normals_and_frame_transforms();
    test_operation_history_is_linked_and_deterministic();
    test_operation_rejects_noncanonical_parameters_and_invalid_final_output();
    return 0;
}
