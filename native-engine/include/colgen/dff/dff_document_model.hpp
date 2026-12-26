#pragma once

#include "colgen/dff/dff_chunk_parser.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace colgen::dff {

enum class DocumentError {
    None,
    InvalidClumpStruct,
    MissingFrameList,
    DuplicateFrameList,
    InvalidFrameList,
    FrameParentOutOfRange,
    FrameHierarchyCycle,
    MissingGeometryList,
    DuplicateGeometryList,
    InvalidGeometryList,
    InvalidMaterialList,
    MaterialReferenceOutOfRange,
    MaterialIndexOutOfRange,
    AtomicCountMismatch,
    InvalidAtomic,
    AtomicFrameOutOfRange,
    AtomicGeometryOutOfRange,
    InvalidClumpObjectSequence,
    ClumpObjectFrameOutOfRange,
    InvalidLight,
    InvalidCamera
};

struct DocumentLimits {
    std::size_t max_frames = 1'000'000U;
    std::size_t max_geometries = 100'000U;
    std::size_t max_atomics = 1'000'000U;
    std::size_t max_lights = 1'000'000U;
    std::size_t max_cameras = 1'000'000U;
    std::size_t max_materials_per_geometry = 65'536U;
};

struct Frame {
    std::array<float, 3> right{};
    std::array<float, 3> up{};
    std::array<float, 3> at{};
    std::array<float, 3> position{};
    std::int32_t parent_index = -1;
    std::uint32_t flags = 0;

    // Keep the source values intact. Consumers validate transforms only when
    // a frame participates in collision geometry (Atomic + parent chain).
    bool transform_finite = true;
    std::uint32_t first_non_finite_component = 0xffffffffU;
    std::uint32_t first_non_finite_bits = 0U;
};

struct Material {
    std::uint32_t flags = 0;
    std::array<std::uint8_t, 4> color_rgba{};
    bool textured = false;
    std::uint32_t reserved = 0;
    std::uint32_t textured_marker = 0;
    std::string texture_name;
    std::string texture_mask_name;
    std::uint32_t texture_filter_addressing = 0U;
    float ambient = 0.0F;
    float specular = 0.0F;
    float diffuse = 0.0F;
};

struct MaterialBinding {
    std::uint32_t material_slot = 0;
    std::uint32_t material_definition = 0;
};

struct GeometryDocument {
    GeometryData data;
    // materials is indexed by RenderWare MaterialList slot for compatibility.
    // Reused slots carry the same value as their canonical definition.
    std::vector<Material> materials;
    std::vector<Material> material_definitions;
    std::vector<std::uint32_t> material_definition_for_slot;
    std::vector<MaterialBinding> struct_triangle_material_bindings;
    std::vector<MaterialBinding> bin_mesh_split_material_bindings;
    std::vector<MaterialBinding> bin_mesh_triangle_material_bindings;
    ParseError geometry_error = ParseError::None;
    std::string geometry_message;
};

struct Atomic {
    std::uint32_t frame_index = 0;
    std::uint32_t geometry_index = 0;
    std::uint32_t flags = 0;
    std::uint32_t reserved = 0;
};

struct DffDocument {
    std::vector<Frame> frames;
    std::vector<GeometryDocument> geometries;
    std::vector<Atomic> atomics;
    // Frame attachments are retained for structural validation even though
    // lights and cameras do not contribute collision geometry.
    std::vector<std::uint32_t> light_frame_indices;
    std::vector<std::uint32_t> camera_frame_indices;
};

struct DocumentResult {
    DocumentError error = DocumentError::None;
    std::size_t error_offset = 0;
    std::string message;
    DffDocument document;

    [[nodiscard]] bool ok() const noexcept { return error == DocumentError::None; }
};

[[nodiscard]] DocumentResult decode_dff_document(
    const Chunk& clump_chunk,
    std::span<const std::uint8_t> bytes,
    const GeometryLimits& geometry_limits = {},
    const DocumentLimits& document_limits = {}
);

[[nodiscard]] const char* to_string(DocumentError error) noexcept;

}  // namespace colgen::dff
