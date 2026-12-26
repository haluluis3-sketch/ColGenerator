#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace colgen::dff {

enum class ParseError {
    None,
    EmptyInput,
    FileTooLarge,
    TruncatedHeader,
    ChunkOutOfBounds,
    TooManyChunks,
    NestingTooDeep,
    MissingClump,
    MultipleClumps,
    InvalidLimits,
    MissingGeometryStruct,
    DuplicateGeometryStruct,
    InvalidNativeDataPlugin,
    UnsupportedNativeGeometry,
    InvalidGeometryStruct,
    GeometryLimitExceeded,
    MissingBinMeshData,
    InvalidBinMesh,
    BinMeshIndexOutOfRange
};

struct Chunk {
    std::uint32_t type = 0;
    std::uint32_t length = 0;
    std::uint32_t library_id = 0;
    std::size_t header_offset = 0;
    std::size_t payload_offset = 0;
    std::size_t end_offset = 0;
    std::vector<Chunk> children;
};

struct ParseLimits {
    std::size_t max_file_bytes = 256U * 1024U * 1024U;
    std::size_t max_chunks = 1'000'000U;
    std::size_t max_depth = 64U;
};

struct ParseResult {
    ParseError error = ParseError::None;
    std::size_t error_offset = 0;
    std::string message;
    std::vector<Chunk> roots;

    [[nodiscard]] bool ok() const noexcept { return error == ParseError::None; }
};

struct GeometryLimits {
    std::size_t max_vertices = 2'000'000U;
    std::size_t max_triangles = 4'000'000U;
    std::size_t max_indices = 12'000'000U;
    std::size_t max_mesh_splits = 1'000'000U;
    std::size_t max_uv_sets = 8U;
    std::size_t max_morph_targets = 64U;
};

struct MorphTarget {
    float sphere[4]{};
    bool has_positions = false;
    bool has_normals = false;
    std::vector<float> positions_xyz;
    std::vector<float> normals_xyz;
};

struct MeshTriangle {
    std::uint32_t indices[3]{};
    std::uint32_t material_index = 0;
};

struct MeshSplit {
    std::uint32_t material_index = 0;
    std::uint32_t declared_index_count = 0;
    std::vector<std::uint32_t> indices;
};

struct GeometryData {
    std::uint16_t flags = 0;
    std::uint8_t uv_set_count = 0;
    bool native_geometry = false;
    bool native_data_plugin_present = false;
    std::size_t native_data_plugin_offset = 0U;
    std::uint32_t native_data_plugin_bytes = 0U;
    std::uint32_t triangle_count = 0;
    std::uint32_t vertex_count = 0;
    std::vector<std::uint8_t> vertex_colors_rgba;
    std::vector<std::vector<float>> uv_sets;
    std::vector<MeshTriangle> struct_triangles;
    std::vector<MorphTarget> morph_targets;
    bool has_bin_mesh = false;
    bool bin_mesh_indices_present = false;
    std::uint32_t bin_mesh_face_type = 0;
    std::vector<MeshSplit> bin_mesh_splits;
    std::vector<MeshTriangle> bin_mesh_triangles;
};

struct GeometryResult {
    ParseError error = ParseError::None;
    std::size_t error_offset = 0;
    std::string message;
    GeometryData geometry;

    [[nodiscard]] bool ok() const noexcept { return error == ParseError::None; }
};

// Reads the RenderWare chunk tree without interpreting STRUCT payload layouts.
// Unknown chunk types are retained as opaque leaf nodes. All offsets are relative
// to the beginning of the supplied byte span.
[[nodiscard]] ParseResult parse_dff_chunks(
    std::span<const std::uint8_t> bytes,
    const ParseLimits& limits = {}
);

// Decodes the non-native Geometry STRUCT payload and optional BinMesh plugin.
// Native platform geometry is reported explicitly as unsupported; no guessed
// vertex decoding is performed. Chunk must be a CHUNK_GEOMETRY node from parse_dff_chunks.
[[nodiscard]] GeometryResult decode_geometry(
    const Chunk& geometry_chunk,
    std::span<const std::uint8_t> bytes,
    const GeometryLimits& limits = {}
);

[[nodiscard]] const char* to_string(ParseError error) noexcept;

}  // namespace colgen::dff
