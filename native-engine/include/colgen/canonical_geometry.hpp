#pragma once

#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace colgen {

struct FrameNode {
    std::int32_t frame_id = -1;
    std::int32_t parent_frame_id = -1;
    std::string name;
    Mat4d local_transform{};
    Mat4d world_transform{};
    bool negative_determinant = false;
};

struct GeometryRef {
    std::uint32_t geometry_index = 0;
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_triangle = 0;
    std::uint32_t triangle_count = 0;
    std::uint32_t source_chunk_offset = 0;
    std::uint32_t renderware_flags = 0;
    std::uint32_t first_uv_set = 0;
    std::uint32_t first_color_byte = 0;
    std::uint32_t color_byte_count = 0;
    std::array<double, 4> morph_target_sphere{};
    bool has_normals = false;
    std::uint8_t uv_set_count = 0;
    bool has_vertex_colors = false;
};

struct AtomicRef {
    std::uint32_t atomic_index = 0;
    std::int32_t frame_id = -1;
    std::uint32_t geometry_index = 0;
};

struct MaterialRef {
    std::uint32_t material_index = 0;
    std::string texture_name;
    bool has_alpha = false;
};

struct ProtectedOpening {
    std::string opening_id;
    Aabb3d bounds{};
    double min_clearance = 0.0;
    bool ambiguous = false;
    ValidationStatus status = ValidationStatus::Valid;
};

struct TopologyMetadata {
    bool has_degenerate_triangles = false;
    bool has_invalid_indices = false;
    bool has_duplicate_vertices = false;
    bool has_open_boundaries = false;
    bool has_non_manifold_edges = false;
    bool has_self_intersections = false;
    std::uint32_t connected_component_count = 0;
    std::vector<ProtectedOpening> protected_openings;
};

struct SourceTraceability {
    std::string source_name;
    std::uint32_t rw_version = 0;
    std::uint32_t chunk_offset = 0;
    std::string decision_note;
};

struct CanonicalGeometry {
    std::string model_name;
    GeometryKind geometry_kind = GeometryKind::IncompleteGeometry;

    std::vector<Vec3d> vertices;
    std::vector<Vec3d> normals;
    std::vector<std::vector<float>> uv_sets;
    std::vector<std::uint8_t> vertex_colors_rgba;
    std::vector<TriangleIndices> triangles;
    std::vector<std::uint32_t> triangle_material_indices;
    std::vector<std::uint32_t> triangle_component_ids;

    std::vector<FrameNode> frames;
    std::vector<GeometryRef> geometries;
    std::vector<AtomicRef> atomics;
    std::vector<MaterialRef> materials;

    Aabb3d bounds_aabb{};
    BoundingSphere3d bounds_sphere{};
    TopologyMetadata topology{};

    std::vector<GeometricFact> geometric_facts;
    std::vector<FunctionalInference> functional_inferences;
    SourceTraceability traceability{};

    ValidationStatus validation_status = ValidationStatus::Unsupported;
    ValidationLevel validation_level = ValidationLevel::L1_BinaryIntegrity;
};

}  // namespace colgen