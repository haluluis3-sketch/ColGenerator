#include <cassert>
#include <array>
#include <cmath>
#include <iostream>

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
    g.vertices = {{0.003,0,0.007},{1.997,0,0.013},{1.991,0,1.997},{0.009,0,1.989}};
    g.triangles = {{0,1,2},{0,2,3}};
    g.triangle_component_ids = {0,0};
    return g;
}

colgen::CanonicalGeometry make_two_disconnected_boxes() {
    auto g = make_box();
    const std::size_t original_vertex_count = g.vertices.size();
    const std::size_t original_triangle_count = g.triangles.size();
    for (std::size_t i = 0; i < original_vertex_count; ++i) {
        const auto& vertex = g.vertices[i];
        g.vertices.push_back({vertex.x + 5.0, vertex.y, vertex.z});
    }
    for (std::size_t i = 0; i < original_triangle_count; ++i) {
        const auto& triangle = g.triangles[i];
        g.triangles.push_back({
            static_cast<std::uint32_t>(triangle.i0 + original_vertex_count),
            static_cast<std::uint32_t>(triangle.i1 + original_vertex_count),
            static_cast<std::uint32_t>(triangle.i2 + original_vertex_count)
        });
    }
    g.triangle_material_indices.assign(g.triangles.size(), 1U);
    // Same upstream owner ID is deliberate: this is one Geometry/Atomic
    // containing two disconnected closed shells.
    g.triangle_component_ids.assign(g.triangles.size(), 0U);
    return g;
}

colgen::CanonicalGeometry make_notched_box() {
    colgen::CanonicalGeometry g{};
    g.model_name = "closed_notched_box";
    g.geometry_kind = colgen::GeometryKind::StandardGeometry;
    const std::array<std::array<double, 2>, 6> outline{{
        {{0.0, 0.0}}, {{1.0, 0.0}}, {{1.0, 0.9}},
        {{0.9, 0.9}}, {{0.9, 1.0}}, {{0.0, 1.0}}
    }};
    for (const auto& point : outline) g.vertices.push_back({point[0], point[1], 0.0});
    for (const auto& point : outline) g.vertices.push_back({point[0], point[1], 1.0});

    // Concave L-shaped caps, triangulated without filling the missing corner.
    const std::array<std::array<std::uint32_t, 3>, 4> top{{
        {{0U, 1U, 3U}}, {{1U, 2U, 3U}},
        {{0U, 3U, 5U}}, {{3U, 4U, 5U}}
    }};
    for (const auto& triangle : top)
        g.triangles.push_back({triangle[0] + 6U, triangle[1] + 6U, triangle[2] + 6U});
    for (const auto& triangle : top)
        g.triangles.push_back({triangle[0], triangle[2], triangle[1]});

    for (std::uint32_t edge = 0U; edge < 6U; ++edge) {
        const std::uint32_t next = (edge + 1U) % 6U;
        g.triangles.push_back({edge, next, next + 6U});
        g.triangles.push_back({edge, next + 6U, edge + 6U});
    }
    g.triangle_material_indices.assign(g.triangles.size(), 1U);
    g.triangle_component_ids.assign(g.triangles.size(), 0U);
    return g;
}

colgen::CanonicalGeometry make_sphere() {
    colgen::CanonicalGeometry g{};
    g.model_name = "icosphere";
    g.geometry_kind = colgen::GeometryKind::StandardGeometry;
    const double t = (1.0 + std::sqrt(5.0)) * 0.5;
    g.vertices = {
        {-1,t,0},{1,t,0},{-1,-t,0},{1,-t,0},
        {0,-1,t},{0,1,t},{0,-1,-t},{0,1,-t},
        {t,0,-1},{t,0,1},{-t,0,-1},{-t,0,1}
    };
    for (auto& v : g.vertices) {
        const double n = std::sqrt(v.x*v.x + v.y*v.y + v.z*v.z);
        v = {v.x/n, v.y/n, v.z/n};
    }
    g.triangles = {
        {0,11,5},{0,5,1},{0,1,7},{0,7,10},{0,10,11},
        {1,5,9},{5,11,4},{11,10,2},{10,7,6},{7,1,8},
        {3,9,4},{3,4,2},{3,2,6},{3,6,8},{3,8,9},
        {4,9,5},{2,4,11},{6,2,10},{8,6,7},{9,8,1}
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

void test_disconnected_shells_are_classified_independently() {
    const auto g = reconstruct(make_two_disconnected_boxes());
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(out.ok);
    assert(out.generated_boxes == 2U);
    assert(out.generated_spheres == 0U);
    assert(out.generated_faces == 0U);
    assert(out.col_model.boxes.size() == 2U);
}

void test_primitive_keeps_explicit_surface_override() {
    const auto g = reconstruct(make_box());
    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.material_overrides = {
        {1U, colgen::GtaPhysicalSurfaceId::WoodSolid}
    };
    const auto out = colgen::col_geom::generate_basic_collision(g, config);
    assert(out.ok && out.generated_boxes == 1U);
    assert(out.col_model.boxes[0].surface.material ==
           static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::WoodSolid));
}

void test_mixed_component_surfaces_fall_back_to_faces() {
    auto input = make_box();
    for (std::size_t i = 0; i < input.triangle_material_indices.size(); ++i) {
        input.triangle_material_indices[i] = (i % 2U == 0U) ? 1U : 2U;
    }
    const auto g = reconstruct(input);
    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.material_overrides = {
        {1U, colgen::GtaPhysicalSurfaceId::WoodSolid},
        {2U, colgen::GtaPhysicalSurfaceId::MetalGate}
    };
    const auto out = colgen::col_geom::generate_basic_collision(g, config);
    assert(out.ok);
    assert(out.generated_boxes == 0U && out.generated_spheres == 0U);
    assert(out.generated_faces == g.triangles.size());
    std::size_t wood_faces = 0U;
    std::size_t metal_faces = 0U;
    for (const auto& face : out.col_model.faces) {
        if (face.surface.material == static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::WoodSolid))
            ++wood_faces;
        if (face.surface.material == static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::MetalGate))
            ++metal_faces;
    }
    assert(wood_faces == 6U);
    assert(metal_faces == 6U);
}

void test_concave_closed_shell_stays_triangle_mesh() {
    const auto g = reconstruct(make_notched_box());
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(out.ok);
    assert(out.generated_boxes == 0U);
    assert(out.generated_spheres == 0U);
    assert(out.generated_faces == g.triangles.size());
    assert(out.col_model.faces.size() == g.triangles.size());
}

void test_sphere_primitive_roundtrip() {
    const auto g = reconstruct(make_sphere());
    const auto out = colgen::col_geom::generate_basic_collision(g);
    if (!out.ok) {
        for (const auto& error : out.diagnostics.errors) {
            std::cerr << "SPHERE DIAG: " << error.error_id << " | "
                      << error.technical_cause << " | " << error.recovery_recommendation << '\n';
        }
        std::cerr << "SPHERE METRICS: components=" << g.topology.connected_component_count
                  << " triangles=" << g.triangles.size()
                  << " material_metadata=" << g.triangle_material_indices.size()
                  << " component_metadata=" << g.triangle_component_ids.size() << '\n';
    }
    assert(out.ok);
    assert(out.generated_spheres == 1u);
    assert(out.generated_boxes == 0u);
    const auto rb = colgen::col::read_col_buffer(
        out.serialized.bytes.data(), out.serialized.bytes.size());
    assert(rb.ok && rb.model.spheres.size() == 1u);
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
        {"opening-001", {{0.5,0.5,0.5},{1.5,1.5,1.5},true}, 0.5, false,
         colgen::ValidationStatus::Valid});
    const auto g = reconstruct(input);
    const auto out = colgen::col_geom::generate_basic_collision(g);
    assert(out.ok);
    assert(out.generated_faces == g.triangles.size());
    assert(out.generated_boxes == 0u);
    assert(out.generated_spheres == 0u);
}

void test_explicit_surface_mapping_is_distinct_from_rw_material_and_category() {
    auto input=make_open_plane();
    input.triangle_material_indices={42u,43u};
    const auto g=reconstruct(input);
    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.object_category=colgen::ObjectCategory::Fence;
    config.surface_classification.default_surface=colgen::GtaPhysicalSurfaceId::Default;
    config.surface_classification.material_overrides={
        {42u,colgen::GtaPhysicalSurfaceId::WoodSolid}
    };
    const auto out=colgen::col_geom::generate_basic_collision(g,config);
    assert(out.ok && out.generated_faces==2u);
    assert(out.col_model.faces[0].surface.material==
           static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::WoodSolid));
    assert(out.col_model.faces[1].surface.material==
           static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::Default));
}

void test_texture_name_infers_gta_physical_surface() {
    auto input = make_open_plane();
    input.triangle_material_indices = {0U, 0U};
    colgen::MaterialRef material{};
    material.material_index = 0U;
    material.texture_name = "metal_chain_fence_diffuse";
    input.materials = {material};
    const auto g = reconstruct(input);

    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.default_surface = colgen::GtaPhysicalSurfaceId::Default;
    const auto out = colgen::col_geom::generate_basic_collision(g, config);
    assert(out.ok && out.generated_faces == 2U);
    for (const auto& face : out.col_model.faces) {
        assert(face.surface.material ==
               static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::MetalChainFence));
    }
}

void test_ambiguous_window_texture_does_not_force_glass() {
    auto input = make_open_plane();
    input.triangle_material_indices = {0U, 0U};
    colgen::MaterialRef material{};
    material.material_index = 0U;
    material.texture_name = "wooden_window_frame";
    input.materials = {material};
    const auto g = reconstruct(input);

    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.default_surface = colgen::GtaPhysicalSurfaceId::Default;
    const auto out = colgen::col_geom::generate_basic_collision(g, config);
    assert(out.ok && out.generated_faces == 2U);
    for (const auto& face : out.col_model.faces) {
        assert(face.surface.material ==
               static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::WoodSolid));
    }
}

void test_explicit_surface_override_precedes_texture_inference() {
    auto input = make_open_plane();
    input.triangle_material_indices = {0U, 0U};
    colgen::MaterialRef material{};
    material.material_index = 0U;
    material.texture_name = "glass_window_diffuse";
    input.materials = {material};
    const auto g = reconstruct(input);

    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.default_surface = colgen::GtaPhysicalSurfaceId::Default;
    config.surface_classification.material_overrides = {
        {0U, colgen::GtaPhysicalSurfaceId::WoodSolid}
    };
    const auto out = colgen::col_geom::generate_basic_collision(g, config);
    assert(out.ok && out.generated_faces == 2U);
    for (const auto& face : out.col_model.faces) {
        assert(face.surface.material ==
               static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::WoodSolid));
    }
}

void test_duplicate_surface_override_keys_are_rejected() {
    auto input=make_open_plane();
    const auto g=reconstruct(input);
    colgen::col_geom::BasicCollisionConfig config{};
    config.surface_classification.material_overrides={
        {1u,colgen::GtaPhysicalSurfaceId::WoodSolid},
        {1u,colgen::GtaPhysicalSurfaceId::MetalGate}
    };
    const auto out=colgen::col_geom::generate_basic_collision(g,config);
    assert(!out.ok);
    assert(!out.diagnostics.errors.empty());
    assert(out.diagnostics.errors.front().error_id=="ERR_COLGEN_SURFACE_CLASSIFICATION");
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
    test_disconnected_shells_are_classified_independently();
    test_primitive_keeps_explicit_surface_override();
    test_mixed_component_surfaces_fall_back_to_faces();
    test_concave_closed_shell_stays_triangle_mesh();
    test_sphere_primitive_roundtrip();
    test_open_mesh_stays_faces();
    test_protected_opening_forces_mesh();
    test_explicit_surface_mapping_is_distinct_from_rw_material_and_category();
    test_texture_name_infers_gta_physical_surface();
    test_ambiguous_window_texture_does_not_force_glass();
    test_explicit_surface_override_precedes_texture_inference();
    test_duplicate_surface_override_keys_are_rejected();
    test_rejects_unsupported_and_empty();
    test_rejects_quantization_overflow();
    return 0;
}
