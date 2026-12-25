#include <cassert>
#include <cmath>

#include "colgen/basic_collision_generator.hpp"
#include "colgen/geometry_reconstruction.hpp"

namespace {

colgen::CanonicalGeometry make_box() {
    colgen::CanonicalGeometry g{};
    g.model_name = "closed_box";
    g.geometry_kind = colgen::GeometryKind::StandardGeometry;
    g.vertices = {
        {0,0,0},{2,0,0},{2,2,0},{0,2,0},
        {0,0,2},{2,0,2},{2,2,2},{0,2,2}
    };
    g.triangles = {
        {0,2,1},{0,3,2},{4,5,6},{4,6,7},
        {0,1,5},{0,5,4},{2,3,7},{2,7,6},
        {0,4,7},{0,7,3},{1,2,6},{1,6,5}
    };
    g.triangle_material_indices.assign(g.triangles.size(), 1u);
    g.triangle_component_ids.assign(g.triangles.size(), 0u);
    return g;
}

colgen::CanonicalGeometry make_open_plane() {
    colgen::CanonicalGeometry g{};
    g.model_name = "open_plane";
    g.geometry_kind = colgen::GeometryKind::StandardGeometry;
    g.vertices = {{0,0,0},{2,0,0},{2,0,2},{0,0,2}};
    g.triangles = {{0,1,2},{0,2,3}};
    g.triangle_component_ids = {0,0};
    return g;
}

colgen::CanonicalGeometry make_sphere() {
    colgen::CanonicalGeometry g{};
    g.model_name = "octa_sphere";
    g.geometry_kind = colgen::GeometryKind::StandardGeometry;
    g.vertices = {{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    g.triangles = {
        {4,0,2},{4,2,1},{4,1,3},{4,3,0},
        {5,2,0},{5,1,2},{5,3,1},{5,0,3}
    };
    g.triangle_component_ids.assign(g.triangles.size(), 0u);
    return g;
}

colgen::CanonicalGeometry reconstruct(const colgen::CanonicalGeometry& input) {
    const auto r = colgen::geom::reconstruct_geometry(input);
    assert(r.reconstructed_ok);
    return r.geometry;
}

void test_box_roundtrip() {
    const auto g = reconstruct(make_box());
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(out.ok);
    assert(out.generated_boxes == 1u);
    assert(out.generated_spheres == 0u);
    assert(out.serialized.ok);
    assert(!out.serialized.bytes.empty());
    assert(out.serialized.quantization.within_range);
    assert(out.serialized.quantization.within_tolerance);
    const auto rb = colgen::col::read_col_buffer(
        out.serialized.bytes.data(), out.serialized.bytes.size());
    assert(rb.ok && rb.model.boxes.size() == 1u);
}

void test_open_mesh_stays_faces() {
    const auto g = reconstruct(make_open_plane());
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(out.ok);
    assert(out.generated_faces == 2u);
    assert(out.generated_boxes == 0u);
    assert(out.generated_spheres == 0u);
}

void test_protected_opening_forces_mesh() {
    auto input = make_box();
    input.topology.protected_openings.push_back(
        {"opening-001", {{0.5,0.5,0.0},{1.5,1.5,1.0},true}, 0.5, false,
         colgen::ValidationStatus::Valid});
    const auto g = reconstruct(input);
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(out.ok);
    assert(out.generated_faces == g.triangles.size());
    assert(out.generated_boxes == 0u);
    assert(out.generated_spheres == 0u);
}

void test_rejects_unsupported_and_empty() {
    colgen::CanonicalGeometry unsupported{};
    unsupported.geometry_kind = colgen::GeometryKind::NativeGeometry;
    const auto a = colgen::col_geom::generate_basic_collision(unsupported);
    assert(!a.ok);
    assert(a.diagnostics.status == colgen::ValidationStatus::Unsupported);

    colgen::CanonicalGeometry empty{};
    empty.geometry_kind = colgen::GeometryKind::StandardGeometry;
    empty.validation_status = colgen::ValidationStatus::Valid;
    const auto b = colgen::col_geom::generate_basic_collision(empty);
    assert(!b.ok && !b.diagnostics.errors.empty());
}

void test_rejects_quantization_overflow() {
    auto input = make_open_plane();
    for (auto& v : input.vertices) v.x += 300.0;
    const auto g = reconstruct(input);
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(!out.ok);
    assert(out.serialized.quantization.overflow_vertex_count > 0u);
}

}  // namespace

int main() {
    test_box_roundtrip();
    test_open_mesh_stays_faces();
    test_protected_opening_forces_mesh();
    test_rejects_unsupported_and_empty();
    test_rejects_quantization_overflow();
    return 0;
}
