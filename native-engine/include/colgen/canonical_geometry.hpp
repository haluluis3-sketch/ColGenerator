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
    std::uint32_t source_flags = 0;
    std::array<std::uint32_t, 12> source_transform_bits{};
    bool source_transform_finite = true;
    std::uint32_t first_non_finite_component = 0xffffffffU;
    std::uint32_t first_non_finite_bits = 0U;
};

enum class SourcePluginDecodeState : std::uint8_t {
    Opaque = 0,
    Decoded = 1,
    RecognizedUnsupported = 2
};

struct SourcePluginRef {
    std::uint32_t geometry_index = 0;
    std::uint32_t plugin_id = 0;
    std::uint64_t source_chunk_offset = 0;
    std::uint32_t payload_size = 0;
    SourcePluginDecodeState decode_state = SourcePluginDecodeState::Opaque;
    std::string payload_sha256;
};

struct GeometryRef {
    std::uint32_t geometry_index = 0;
    std::uint32_t first_vertex = 0;
    std::uint32_t vertex_count = 0;
    std::uint32_t first_triangle = 0;
    std::uint32_t triangle_count = 0;
    std::uint32_t source_chunk_offset = 0;
    std::uint32_t first_source_plugin = 0;
    std::uint32_t source_plugin_count = 0;
    std::uint32_t renderware_flags = 0;
    std::uint32_t first_uv_set = 0;
    std::uint32_t first_color_byte = 0;
    std::uint32_t color_byte_count = 0;
    std::uint32_t first_material = 0;
    std::uint32_t material_count = 0;
    std::uint32_t first_material_slot = 0;
    std::uint32_t material_slot_count = 0;
    std::uint32_t first_struct_triangle = 0;
    std::uint32_t struct_triangle_count = 0;
    std::uint32_t first_bin_mesh_triangle = 0;
    std::uint32_t bin_mesh_triangle_count = 0;
    std::uint32_t first_bin_mesh_split = 0;
    std::uint32_t bin_mesh_split_count = 0;
    std::uint32_t bin_mesh_face_type = 0;
    std::uint32_t morph_target_count = 0;
    std::array<double, 4> morph_target_sphere{};
    bool has_positions = false;
    bool has_normals = false;
    bool has_bin_mesh = false;
    bool bin_mesh_indices_present = false;
    std::uint8_t uv_set_count = 0;
    bool has_vertex_colors = false;
};

struct AtomicRef {
    std::uint32_t atomic_index = 0;
    std::int32_t frame_id = -1;
    std::uint32_t geometry_index = 0;
    std::uint32_t source_flags = 0;
    std::uint32_t source_reserved = 0;
};

struct MaterialRef {
    std::uint32_t material_index = 0;
    std::uint32_t source_geometry_index = 0;
    std::uint32_t source_definition_index = 0;
    std::uint32_t renderware_flags = 0;
    std::uint32_t source_reserved = 0;
    std::uint32_t textured_marker = 0;
    std::array<std::uint8_t, 4> color_rgba{};
    bool textured = false;
    float ambient = 0.0F;
    float specular = 0.0F;
    float diffuse = 0.0F;
    std::string texture_name;
    std::string texture_mask_name;
    std::uint32_t texture_filter_addressing = 0U;
    bool has_alpha = false;
};

struct SourceTriangleRef {
    std::uint32_t geometry_index = 0;
    std::uint32_t vertex0 = 0;
    std::uint32_t vertex1 = 0;
    std::uint32_t vertex2 = 0;
    std::uint32_t material_slot = 0;
    std::uint32_t material_definition = 0;
};

struct BinMeshSplitRef {
    std::uint32_t geometry_index = 0;
    std::uint32_t material_slot = 0;
    std::uint32_t material_definition = 0;
    std::uint32_t face_type = 0;
    std::uint32_t first_index = 0;
    std::uint32_t index_count = 0;
    std::uint32_t declared_index_count = 0;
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
    ObjectCategory object_category = ObjectCategory::Unknown;

    std::vector<Vec3d> vertices;
    std::vector<Vec3d> normals;
    std::vector<std::vector<float>> uv_sets;
    std::vector<std::uint8_t> vertex_colors_rgba;
    std::vector<TriangleIndices> triangles;
    std::vector<std::uint32_t> triangle_material_indices;
    std::vector<std::uint32_t> triangle_component_ids;
    std::vector<std::uint32_t> triangle_material_slots;
    std::vector<std::uint32_t> triangle_material_local_definitions;
    std::vector<SourceTriangleRef> source_struct_triangles;
    std::vector<SourceTriangleRef> source_bin_mesh_triangles;
    std::vector<std::uint32_t> bin_mesh_indices;

    std::vector<FrameNode> frames;
    std::vector<GeometryRef> geometries;
    std::vector<SourcePluginRef> source_plugins;
    std::vector<AtomicRef> atomics;
    std::vector<MaterialRef> materials;
    std::vector<std::uint32_t> material_slot_to_definition;
    std::vector<BinMeshSplitRef> bin_mesh_splits;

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