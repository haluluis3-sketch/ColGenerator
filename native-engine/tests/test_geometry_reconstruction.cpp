#include <cassert>
#include <string>
#include "colgen/geometry_reconstruction.hpp"

using colgen::CanonicalGeometry;
using colgen::GeometryKind;
using colgen::TriangleIndices;
using colgen::Vec3d;

namespace {
CanonicalGeometry make_mesh() {
    CanonicalGeometry g{};
    g.model_name="geometry_reconstruction_fixture";
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{2,0,0},{0,2,0},{0,0,0},{4,0,0},{5,0,0},{4,1,0}};
    g.triangles={{3,1,2},{0,0,1},{4,5,6}};
    g.triangle_material_indices={0,0,0};
    g.triangle_component_ids={1,1,2};
    return g;
}
void test_duplicate_degenerate_zero_area_and_determinism() {
    auto g=make_mesh();
    // Add a distinct-index collinear triangle to exercise the zero-area counter.
    g.vertices.push_back({7,0,0});
    g.vertices.push_back({8,0,0});
    g.vertices.push_back({9,0,0});
    g.triangles.push_back({7,8,9});
    // Keep per-face metadata aligned after extending the triangle stream.
    g.triangle_material_indices.push_back(0);
    g.triangle_component_ids.push_back(2);
    const auto a=colgen::geom::reconstruct_geometry(g);
    const auto b=colgen::geom::reconstruct_geometry(g);
    assert(a.reconstructed_ok);
    assert(a.duplicate_vertex_count==1);
    assert(a.degenerate_triangle_count==1);
    assert(a.zero_area_triangle_count==1);
    assert(a.valid_triangle_count==2);
    assert(a.geometry.topology.has_open_boundaries);
    assert(a.geometry.topology.connected_component_count==2);
    assert(!a.geometry.geometric_facts.empty());
    assert(!a.geometry.functional_inferences.empty());
    assert(colgen::geom::compute_canonical_fingerprint_hex(a.geometry)==
           colgen::geom::compute_canonical_fingerprint_hex(b.geometry));
}
void test_non_manifold_edge() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,-1,0},{0,0,1}};
    g.triangles={{0,1,2},{1,0,3},{0,1,4}};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.non_manifold_edge_count==1);
}
void test_invalid_indices_are_reported() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0}};
    g.triangles={{0,1,2},{0,1,99}};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(!r.reconstructed_ok);
    assert(r.invalid_index_triangle_count==1);
}
void test_material_boundary_is_not_welded() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0},{-1,0,0},{0,-1,0}};
    g.triangles={{0,1,2},{3,4,5}};
    g.triangle_material_indices={4,43};
    g.triangle_component_ids={0,0};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==6);
    assert(r.duplicate_vertex_count==0);
    assert(r.seam_protected_vertex_count>=1);
    assert(r.geometry.triangle_material_indices==g.triangle_material_indices);
}

void test_component_boundary_is_not_welded() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0},{-1,0,0},{0,-1,0}};
    g.triangles={{0,1,2},{3,4,5}};
    g.triangle_material_indices={4,4};
    g.triangle_component_ids={0,1};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==6);
    assert(r.duplicate_vertex_count==0);
    assert(r.seam_protected_vertex_count>=1);
}

void test_normal_seam_is_not_welded() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0},{-1,0,0},{0,-1,0}};
    g.triangles={{0,1,2},{3,4,5}};
    g.triangle_material_indices={7,7};
    g.triangle_component_ids={0,0};
    g.normals={{0,0,1},{0,0,1},{0,0,1},{0,0,-1},{0,0,1},{0,0,1}};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==6);
    assert(r.duplicate_vertex_count==0);
    assert(r.seam_protected_vertex_count>=1);
    assert(r.geometry.normals.size()==6);
}

void test_uv_seam_is_not_welded() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0},{-1,0,0},{0,-1,0}};
    g.triangles={{0,1,2},{3,4,5}};
    g.triangle_material_indices={7,7};
    g.triangle_component_ids={0,0};
    g.uv_sets={{0,0,1,0,0,1,0.5F,0.5F,1,0,0,1}};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==6);
    assert(r.duplicate_vertex_count==0);
    assert(r.seam_protected_vertex_count>=1);
    assert(r.geometry.uv_sets.size()==1 && r.geometry.uv_sets[0].size()==12);
}

void test_color_seam_is_not_welded() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0},{-1,0,0},{0,-1,0}};
    g.triangles={{0,1,2},{3,4,5}};
    g.triangle_material_indices={7,7};
    g.triangle_component_ids={0,0};
    g.vertex_colors_rgba={
        255,255,255,255, 255,255,255,255, 255,255,255,255,
        0,0,0,255, 255,255,255,255, 255,255,255,255
    };
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==6);
    assert(r.duplicate_vertex_count==0);
    assert(r.seam_protected_vertex_count>=1);
    assert(r.geometry.vertex_colors_rgba.size()==24);
}

void test_weld_compacts_all_aligned_attributes() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0},{0,0,0}};
    g.triangles={{0,1,2},{3,2,1}};
    g.triangle_material_indices={9,9};
    g.triangle_component_ids={2,2};
    g.normals={{0,0,1},{0,0,1},{0,0,1},{0,0,1}};
    g.uv_sets={{0,0,1,0,0,1,0,0}};
    g.vertex_colors_rgba={
        10,20,30,40, 50,60,70,80, 90,100,110,120, 10,20,30,40
    };
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==3);
    assert(r.duplicate_vertex_count==1);
    assert(r.geometry.normals.size()==3);
    assert(r.geometry.uv_sets.size()==1 && r.geometry.uv_sets[0].size()==6);
    assert(r.geometry.vertex_colors_rgba.size()==12);
    assert(r.geometry.uv_sets[0][0]==0.0F && r.geometry.uv_sets[0][1]==0.0F);
    assert(r.geometry.vertex_colors_rgba[0]==10 && r.geometry.vertex_colors_rgba[3]==40);
}

void test_sub_epsilon_detail_is_not_welded_by_default() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{5e-10,0,0},{0,1,0}};
    g.triangles={{0,1,2}};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(r.reconstructed_ok);
    assert(r.geometry.vertices.size()==3);
    assert(r.duplicate_vertex_count==0);
    colgen::geom::ReconstructionConfig approximate{};
    approximate.duplicate_vertex_epsilon=1e-9;
    const auto merged=colgen::geom::reconstruct_geometry(g,approximate);
    assert(merged.geometry.vertices.size()==2);
    assert(merged.degenerate_triangle_count==1);
}

void test_incomplete_face_metadata_is_rejected() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    g.vertices={{0,0,0},{1,0,0},{0,1,0}};
    g.triangles={{0,1,2},{0,2,1}};
    g.triangle_material_indices={17U};
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(!r.reconstructed_ok);
    assert(r.geometry.validation_status==colgen::ValidationStatus::Invalid);
    assert(!r.diagnostics.errors.empty());
    assert(r.diagnostics.errors.front().error_id=="ERR_GEOM_FACE_ATTRIBUTE_LAYOUT");
}

void test_empty_mesh_is_not_fabricated() {
    CanonicalGeometry g{};
    g.geometry_kind=GeometryKind::StandardGeometry;
    const auto r=colgen::geom::reconstruct_geometry(g);
    assert(!r.reconstructed_ok);
    assert(r.geometry.vertices.empty() && r.geometry.triangles.empty());
    assert(r.geometry.validation_status==colgen::ValidationStatus::Invalid);
}
}
int main() {
    test_duplicate_degenerate_zero_area_and_determinism();
    test_non_manifold_edge();
    test_invalid_indices_are_reported();
    test_material_boundary_is_not_welded();
    test_component_boundary_is_not_welded();
    test_normal_seam_is_not_welded();
    test_uv_seam_is_not_welded();
    test_color_seam_is_not_welded();
    test_weld_compacts_all_aligned_attributes();
    test_sub_epsilon_detail_is_not_welded_by_default();
    test_incomplete_face_metadata_is_rejected();
    test_empty_mesh_is_not_fabricated();
    return 0;
}
