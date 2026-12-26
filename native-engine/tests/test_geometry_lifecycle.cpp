#include "colgen/geometry_lifecycle.hpp"

#include <cassert>
#include <cctype>
#include <string>
#include <stdexcept>
#include <type_traits>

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

geometry::SourceGeometry make_source(const CanonicalGeometry& geometry) {
    return geometry::make_source_geometry(
        geometry, geometry::SourceDescriptor{"fixture.dff", std::string(64, 'a'), 128, 0x1803ffffu});
}

DiagnosticLog valid_diagnostics(const CanonicalGeometry& geometry) {
    DiagnosticLog diagnostics{};
    diagnostics.status = geometry.validation_status;
    diagnostics.level = geometry.validation_level;
    return diagnostics;
}

void append_final_validation(geometry::WorkingGeometry& working) {
    if (working.coordinate_space != geometry::CoordinateSpace::ModelLocal ||
        (working.transform_state != geometry::TransformState::Applied &&
         working.transform_state != geometry::TransformState::MirroredApplied)) {
        const auto transformed = working.geometry;
        const auto transform_diagnostics = valid_diagnostics(transformed);
        assert(geometry::append_operation(working, geometry::OperationKind::Transform,
            "resolve_identity_transform", "{\"identity\":true}", transformed, transform_diagnostics,
            nullptr, geometry::CoordinateSpace::ModelLocal, geometry::TransformState::Applied));
    }
    const auto output = working.geometry;
    const auto diagnostics = valid_diagnostics(output);
    assert(geometry::append_operation(working, geometry::OperationKind::Validation,
        "final_geometry_validation", "{\"level\":2,\"status\":\"valid\"}", output, diagnostics));
}

void test_sha256_known_vectors_and_invalid_source_digest() {
    assert(geometry::compute_sha256_hex(nullptr, 0) ==
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const std::uint8_t abc[] = {'a', 'b', 'c'};
    assert(geometry::compute_sha256_hex(abc, sizeof(abc)) ==
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    assert(geometry::compute_sha256_hex(nullptr, 1).empty());

    bool rejected = false;
    try {
        (void)geometry::make_source_geometry(fixture(),
            geometry::SourceDescriptor{"bad.dff", "not-a-sha256", 10, 0});
    } catch (const std::invalid_argument&) {
        rejected = true;
    }
    assert(rejected);
}

void test_source_is_immutable_and_working_is_independent() {
    static_assert(!std::is_move_constructible_v<geometry::SourceGeometry>);
    static_assert(!std::is_copy_assignable_v<geometry::SourceGeometry>);
    static_assert(!std::is_copy_assignable_v<geometry::CollisionGeometry>);
    const auto source = make_source(fixture());
    const auto original_fingerprint = source.content_fingerprint();
    auto uppercase_descriptor = geometry::SourceDescriptor{
        "fixture.dff", std::string(64, 'A'), 128, 0x1803ffffu
    };
    const auto uppercase_source = geometry::make_source_geometry(fixture(), uppercase_descriptor);
    assert(uppercase_source.source_id() == source.source_id());
    assert(original_fingerprint.size() == 64);
    for (const unsigned char ch : original_fingerprint) assert(std::isxdigit(ch) != 0);

    auto working = geometry::make_working_geometry(source);
    working.geometry.vertices[0].x = 5.0;
    assert(source.geometry().vertices[0].x == 0.0);
    assert(source.content_fingerprint() == original_fingerprint);
    assert(working.source_id == source.source_id());
    assert(working.coordinate_space == geometry::CoordinateSpace::RenderWareGeometryLocal);
    assert(working.transform_state == geometry::TransformState::Unresolved);
}

void test_fingerprint_covers_geometry_and_metadata_arrays() {
    const auto a = fixture();
    auto b = fixture();
    b.normals[0].z = 0.5;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.frames.push_back(FrameNode{});
    b.frames[0].local_transform.m[12] = 2.0;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.triangle_material_indices.push_back(99);
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.triangle_component_ids.push_back(99);
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.topology.has_open_boundaries = true;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.geometries.push_back(GeometryRef{});
    b.geometries.back().geometry_index = 3U;
    b.geometries.back().vertex_count = 12U;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.uv_sets.push_back({0.0F, 0.5F, 1.0F});
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.vertex_colors_rgba = {255U, 128U, 64U, 255U};
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.atomics.push_back(AtomicRef{2U, 0, 1U, 0x20U});
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.frames.push_back(FrameNode{});
    b.frames.back().source_flags = 0x40U;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.frames.push_back(FrameNode{});
    b.frames.back().source_transform_bits[0] = 0x80000000U;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.materials.push_back(MaterialRef{});
    b.materials.back().ambient = 0.75F;
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.source_struct_triangles.push_back(SourceTriangleRef{0U, 0U, 1U, 2U, 0U, 0U});
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.bin_mesh_splits.push_back(BinMeshSplitRef{0U, 0U, 0U, 0U, 0U, 3U, 3U});
    b.bin_mesh_indices = {0U, 1U, 2U};
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.material_slot_to_definition = {0U, 0U};
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));

    b = fixture();
    b.triangle_material_local_definitions = {4U};
    assert(geometry::compute_geometry_fingerprint(a) != geometry::compute_geometry_fingerprint(b));
}

void test_operation_history_and_processing_state_are_deterministic() {
    const auto source = make_source(fixture());
    auto first = geometry::make_working_geometry(source);
    auto second = geometry::make_working_geometry(source);
    auto output = first.geometry;
    output.vertices[0].x = 0.25;
    const auto diagnostics = valid_diagnostics(output);

    assert(geometry::append_operation(first, geometry::OperationKind::Transform,
        "resolve_atomic_transform", "{\"matrix\":\"fixture\"}", output, diagnostics,
        nullptr, geometry::CoordinateSpace::ModelLocal, geometry::TransformState::Applied));
    assert(geometry::append_operation(second, geometry::OperationKind::Transform,
        "resolve_atomic_transform", "{\"matrix\":\"fixture\"}", output, diagnostics,
        nullptr, geometry::CoordinateSpace::ModelLocal, geometry::TransformState::Applied));

    assert(first.operation_history.size() == 1);
    const auto& record = first.operation_history.front();
    assert(record.operation_id == second.operation_history.front().operation_id);
    assert(record.revision_before != record.revision_after);
    assert(record.input_fingerprint == source.content_fingerprint());
    assert(record.output_fingerprint == first.content_fingerprint);
    assert(first.revision_id == record.revision_after);
    assert(first.geometry.vertices[0].x == 0.25);
    assert(first.coordinate_space == geometry::CoordinateSpace::ModelLocal);
    assert(first.transform_state == geometry::TransformState::Applied);

    append_final_validation(first);
    append_final_validation(second);
    const auto collision = geometry::make_collision_geometry(first, ValidationStatus::Valid,
        ValidationLevel::L2_GeometricIntegrity);
    assert(collision.has_value());
    assert(collision->operation_history.size() == 2);
    assert(collision->coordinate_space == geometry::CoordinateSpace::ModelLocal);
    assert(collision->transform_state == geometry::TransformState::Applied);
}

void test_invalid_json_and_mismatched_validation_are_rejected_without_mutation() {
    const auto source = make_source(fixture());
    auto working = geometry::make_working_geometry(source);
    const auto original_revision = working.revision_id;
    const auto original_fingerprint = working.content_fingerprint;
    auto output = working.geometry;
    auto diagnostics = valid_diagnostics(output);

    assert(!geometry::append_operation(working, geometry::OperationKind::Repair,
        "repair", "distance=0.1", output, diagnostics));
    assert(!geometry::append_operation(working, geometry::OperationKind::Repair,
        "repair", "{\"distance\":}", output, diagnostics));
    assert(!geometry::append_operation(working, geometry::OperationKind::Repair,
        "repair", "{\"distance\":01}", output, diagnostics));
    assert(!geometry::append_operation(working, geometry::OperationKind::Repair,
        "repair", "[1,2,3]", output, diagnostics));

    auto mismatched = diagnostics;
    mismatched.level = ValidationLevel::L4_NumericalAccuracy;
    assert(!geometry::append_operation(working, geometry::OperationKind::Validation,
        "validation", "{\"level\":4}", output, mismatched));

    assert(working.operation_history.empty());
    assert(working.revision_id == original_revision);
    assert(working.content_fingerprint == original_fingerprint);
}

void test_collision_requires_recorded_validation_and_intact_provenance() {
    const auto source = make_source(fixture());
    auto working = geometry::make_working_geometry(source);

    assert(!geometry::make_collision_geometry(working, ValidationStatus::Valid,
        ValidationLevel::L2_GeometricIntegrity).has_value());

    append_final_validation(working);
    assert(geometry::make_collision_geometry(working, ValidationStatus::Valid,
        ValidationLevel::L2_GeometricIntegrity).has_value());

    auto modified_geometry = working;
    modified_geometry.geometry.vertices[0].x += 0.5;
    assert(!geometry::make_collision_geometry(modified_geometry, ValidationStatus::Valid,
        ValidationLevel::L2_GeometricIntegrity).has_value());

    auto modified_history = working;
    modified_history.operation_history.back().operation_name = "forged_validation";
    assert(!geometry::make_collision_geometry(modified_history, ValidationStatus::Valid,
        ValidationLevel::L2_GeometricIntegrity).has_value());

    assert(!geometry::make_collision_geometry(working, ValidationStatus::Valid,
        ValidationLevel::L4_NumericalAccuracy).has_value());
}

}  // namespace

int main() {
    test_sha256_known_vectors_and_invalid_source_digest();
    test_source_is_immutable_and_working_is_independent();
    test_fingerprint_covers_geometry_and_metadata_arrays();
    test_operation_history_and_processing_state_are_deterministic();
    test_invalid_json_and_mismatched_validation_are_rejected_without_mutation();
    test_collision_requires_recorded_validation_and_intact_provenance();
    return 0;
}
