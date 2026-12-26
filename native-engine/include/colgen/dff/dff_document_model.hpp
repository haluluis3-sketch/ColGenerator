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
    AtomicGeometryOutOfRange
};

struct DocumentLimits {
    std::size_t max_frames = 1'000'000U;
    std::size_t max_geometries = 100'000U;
    std::size_t max_atomics = 1'000'000U;
    std::size_t max_materials_per_geometry = 65'536U;
};

struct Frame {
    std::array<float, 3> right{};
    std::array<float, 3> up{};
    std::array<float, 3> at{};
    std::array<float, 3> position{};
    std::int32_t parent_index = -1;
    std::uint32_t flags = 0;
};

struct Material {
    std::uint32_t flags = 0;
    std::array<std::uint8_t, 4> color_rgba{};
    bool textured = false;
    float ambient = 0.0F;
    float specular = 0.0F;
    float diffuse = 0.0F;
};

struct GeometryDocument {
    GeometryData data;
    std::vector<Material> materials;
    ParseError geometry_error = ParseError::None;
    std::string geometry_message;
};

struct Atomic {
    std::uint32_t frame_index = 0;
    std::uint32_t geometry_index = 0;
    std::uint32_t flags = 0;
};

struct DffDocument {
    std::vector<Frame> frames;
    std::vector<GeometryDocument> geometries;
    std::vector<Atomic> atomics;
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
