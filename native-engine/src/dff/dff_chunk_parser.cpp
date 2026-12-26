#include "colgen/dff/dff_chunk_parser.hpp"

#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace colgen::dff {
namespace {

constexpr std::uint32_t kChunkExtension = 3;
constexpr std::uint32_t kChunkTexture = 6;
constexpr std::uint32_t kChunkTextureNative = 21;
constexpr std::uint32_t kChunkTextureDictionary = 22;
constexpr std::uint32_t kChunkMaterial = 7;
constexpr std::uint32_t kChunkMaterialList = 8;
constexpr std::uint32_t kChunkFrameList = 14;
constexpr std::uint32_t kChunkGeometry = 15;
constexpr std::uint32_t kChunkCamera = 5;
constexpr std::uint32_t kChunkClump = 16;
constexpr std::uint32_t kChunkLight = 18;
constexpr std::uint32_t kChunkAtomic = 20;
constexpr std::uint32_t kChunkGeometryList = 26;
constexpr std::size_t kHeaderSize = 12;

bool is_container(std::uint32_t type) noexcept {
    switch (type) {
        case kChunkExtension:
        case kChunkTexture:
        case kChunkTextureNative:
        case kChunkTextureDictionary:
        case kChunkMaterial:
        case kChunkMaterialList:
        case kChunkFrameList:
        case kChunkGeometry:
        case kChunkClump:
        case kChunkLight:
        case kChunkCamera:
        case kChunkAtomic:
        case kChunkGeometryList:
            return true;
        default:
            return false;
    }
}

std::uint32_t read_u32_le(std::span<const std::uint8_t> bytes, std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

struct Parser {
    std::span<const std::uint8_t> bytes;
    const ParseLimits& limits;
    ParseResult result;
    std::size_t chunk_count = 0;

    bool fail(ParseError error, std::size_t offset, const char* message) {
        result.error = error;
        result.error_offset = offset;
        result.message = message;
        return false;
    }

    bool parse_range(std::size_t begin, std::size_t end, std::size_t depth,
                     std::vector<Chunk>& output) {
        if (depth > limits.max_depth) {
            return fail(ParseError::NestingTooDeep, begin, "RenderWare chunk nesting limit exceeded.");
        }

        std::size_t cursor = begin;
        while (cursor < end) {
            const std::size_t remaining = end - cursor;
            if (remaining < kHeaderSize) {
                return fail(ParseError::TruncatedHeader, cursor, "Incomplete RenderWare chunk header.");
            }
            if (chunk_count >= limits.max_chunks) {
                return fail(ParseError::TooManyChunks, cursor, "RenderWare chunk count limit exceeded.");
            }

            const std::uint32_t type = read_u32_le(bytes, cursor);
            const std::uint32_t length = read_u32_le(bytes, cursor + 4);
            const std::uint32_t library_id = read_u32_le(bytes, cursor + 8);
            const std::size_t payload = cursor + kHeaderSize;

            // Compare the declared payload length with the enclosing boundary
            // before adding it, avoiding integer wraparound and out-of-range reads.
            if (static_cast<std::uint64_t>(length) >
                static_cast<std::uint64_t>(end - payload)) {
                return fail(ParseError::ChunkOutOfBounds, cursor,
                            "RenderWare chunk payload exceeds its enclosing boundary.");
            }

            const std::size_t chunk_end = payload + static_cast<std::size_t>(length);
            Chunk chunk;
            chunk.type = type;
            chunk.length = length;
            chunk.library_id = library_id;
            chunk.header_offset = cursor;
            chunk.payload_offset = payload;
            chunk.end_offset = chunk_end;
            ++chunk_count;

            if (is_container(type) &&
                !parse_range(payload, chunk_end, depth + 1U, chunk.children)) {
                return false;
            }

            output.push_back(std::move(chunk));
            cursor = chunk_end;
        }
        return cursor == end;
    }
};

}  // namespace

ParseResult parse_dff_chunks(std::span<const std::uint8_t> bytes, const ParseLimits& limits) {
    ParseResult empty;
    if (bytes.empty()) {
        empty.error = ParseError::EmptyInput;
        empty.message = "DFF input is empty.";
        return empty;
    }
    if (bytes.size() > limits.max_file_bytes) {
        empty.error = ParseError::FileTooLarge;
        empty.message = "DFF input exceeds the configured file-size limit.";
        return empty;
    }
    if (limits.max_chunks == 0U || limits.max_depth == 0U) {
        empty.error = ParseError::InvalidLimits;
        empty.message = "Parser limits must allow at least one chunk and one nesting level.";
        return empty;
    }

    Parser parser{bytes, limits, {}, 0U};
    if (!parser.parse_range(0U, bytes.size(), 0U, parser.result.roots)) {
        return std::move(parser.result);
    }

    std::size_t clump_count = 0;
    for (const Chunk& root : parser.result.roots) {
        if (root.type == kChunkClump) ++clump_count;
    }
    if (clump_count == 0U) {
        parser.result.error = ParseError::MissingClump;
        parser.result.message = "No top-level RenderWare CLUMP chunk was found.";
    } else if (clump_count > 1U) {
        parser.result.error = ParseError::MultipleClumps;
        parser.result.message = "More than one top-level RenderWare CLUMP chunk was found.";
    }
    return std::move(parser.result);
}


namespace {

constexpr std::uint32_t kChunkStruct = 1U;
constexpr std::uint32_t kChunkBinMesh = 0x50EU;
constexpr std::uint32_t kChunkNativeData = 0x510U;
constexpr std::uint16_t kFlagTextured = 0x04U;
constexpr std::uint16_t kFlagPrelit = 0x08U;
constexpr std::uint16_t kFlagTextured2 = 0x80U;
constexpr std::uint16_t kKnownGeometryFlags = 0x00FFU;
constexpr std::size_t kGeometryUvCapacity = 8U;

struct Cursor {
    std::span<const std::uint8_t> bytes;
    std::size_t position;
    std::size_t end;

    bool can_read(std::size_t count) const noexcept {
        return position <= end && count <= end - position;
    }
    bool read_u8(std::uint8_t& value) {
        if (!can_read(1U)) return false;
        value = bytes[position++];
        return true;
    }
    bool read_u16(std::uint16_t& value) {
        if (!can_read(2U)) return false;
        value = static_cast<std::uint16_t>(bytes[position]) |
                static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[position + 1U]) << 8U);
        position += 2U;
        return true;
    }
    bool read_u32(std::uint32_t& value) {
        if (!can_read(4U)) return false;
        value = read_u32_le(bytes, position);
        position += 4U;
        return true;
    }
    bool read_f32(float& value) {
        std::uint32_t raw = 0;
        if (!read_u32(raw)) return false;
        std::memcpy(&value, &raw, sizeof(value));
        return std::isfinite(value);
    }
    bool skip(std::size_t count) {
        if (!can_read(count)) return false;
        position += count;
        return true;
    }
};

bool checked_product(std::size_t a, std::size_t b, std::size_t& result) noexcept {
    if (a != 0U && b > std::numeric_limits<std::size_t>::max() / a) return false;
    result = a * b;
    return true;
}

bool chunk_payload_cursor(const Chunk& chunk, std::span<const std::uint8_t> bytes, Cursor& cursor) {
    if (chunk.payload_offset > chunk.end_offset || chunk.end_offset > bytes.size() ||
        chunk.end_offset - chunk.payload_offset != chunk.length) return false;
    cursor = Cursor{bytes, chunk.payload_offset, chunk.end_offset};
    return true;
}

std::uint32_t rw_version(std::uint32_t library_id) noexcept {
    if ((library_id & 0xFFFF0000U) != 0U) {
        return ((library_id >> 14U) & 0x3FF00U) |
               ((library_id >> 16U) & 0x3FU) | 0x30000U;
    }
    return library_id << 8U;
}

GeometryResult geometry_failure(ParseError error, std::size_t offset, const char* message) {
    GeometryResult result;
    result.error = error;
    result.error_offset = offset;
    result.message = message;
    return result;
}

}  // namespace

GeometryResult decode_geometry(const Chunk& geometry_chunk,
                               std::span<const std::uint8_t> bytes,
                               const GeometryLimits& limits) {
    if (geometry_chunk.type != kChunkGeometry) {
        return geometry_failure(ParseError::InvalidGeometryStruct, geometry_chunk.header_offset,
                               "Chunk is not a RenderWare GEOMETRY chunk.");
    }
    if (limits.max_vertices == 0U || limits.max_triangles == 0U ||
        limits.max_indices == 0U || limits.max_mesh_splits == 0U ||
        limits.max_uv_sets == 0U || limits.max_uv_sets > kGeometryUvCapacity || limits.max_morph_targets == 0U) {
        return geometry_failure(ParseError::InvalidLimits, geometry_chunk.header_offset,
                               "Geometry decoder limits are invalid.");
    }

    const Chunk* structure = nullptr;
    for (const Chunk& child : geometry_chunk.children) {
        if (child.type == kChunkStruct) {
            if (structure != nullptr) {
                return geometry_failure(ParseError::DuplicateGeometryStruct, child.header_offset,
                                       "GEOMETRY contains multiple STRUCT chunks.");
            }
            structure = &child;
        }
    }
    if (structure == nullptr) {
        return geometry_failure(ParseError::MissingGeometryStruct, geometry_chunk.header_offset,
                               "GEOMETRY has no STRUCT chunk.");
    }

    Cursor cursor{bytes, 0U, 0U};
    if (!chunk_payload_cursor(*structure, bytes, cursor)) {
        return geometry_failure(ParseError::ChunkOutOfBounds, structure->header_offset,
                               "GEOMETRY STRUCT payload is outside the input buffer.");
    }

    GeometryResult result;
    GeometryData& geometry = result.geometry;
    std::uint8_t native_flag = 0;
    std::uint32_t morph_target_count = 0;
    if (!cursor.read_u16(geometry.flags) ||
        !cursor.read_u8(geometry.uv_set_count) ||
        !cursor.read_u8(native_flag) ||
        !cursor.read_u32(geometry.triangle_count) ||
        !cursor.read_u32(geometry.vertex_count) ||
        !cursor.read_u32(morph_target_count)) {
        return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                               "GEOMETRY STRUCT header is truncated.");
    }
    if (native_flag > 1U) {
        return geometry_failure(ParseError::InvalidGeometryStruct, structure->payload_offset + 3U,
                               "GEOMETRY native marker must be 0 or 1.");
    }
    geometry.native_geometry = native_flag != 0U;
    if ((geometry.flags & static_cast<std::uint16_t>(~kKnownGeometryFlags)) != 0U) {
        return geometry_failure(ParseError::InvalidGeometryStruct, structure->payload_offset,
                               "GEOMETRY STRUCT contains reserved or unsupported geometry flag bits.");
    }

    const Chunk* native_data_plugin = nullptr;
    for (const Chunk& child : geometry_chunk.children) {
        if (child.type != kChunkExtension) continue;
        for (const Chunk& plugin : child.children) {
            if (plugin.type != kChunkNativeData) continue;
            if (native_data_plugin != nullptr) {
                return geometry_failure(ParseError::InvalidNativeDataPlugin, plugin.header_offset,
                                       "GEOMETRY contains multiple Native Data PLG chunks.");
            }
            native_data_plugin = &plugin;
        }
    }
    if (geometry.native_geometry != (native_data_plugin != nullptr)) {
        return geometry_failure(ParseError::InvalidNativeDataPlugin,
                               native_data_plugin != nullptr ? native_data_plugin->header_offset
                                                             : structure->header_offset,
                               geometry.native_geometry
                                   ? "Native GEOMETRY is missing its Native Data PLG."
                                   : "Non-native GEOMETRY unexpectedly contains a Native Data PLG.");
    }
    if (native_data_plugin != nullptr) {
        geometry.native_data_plugin_present = true;
        geometry.native_data_plugin_offset = native_data_plugin->header_offset;
        geometry.native_data_plugin_bytes = native_data_plugin->length;
    }

    if (geometry.vertex_count > limits.max_vertices ||
        geometry.triangle_count > limits.max_triangles ||
        morph_target_count == 0U || morph_target_count > limits.max_morph_targets) {
        return geometry_failure(ParseError::GeometryLimitExceeded, structure->header_offset,
                               "GEOMETRY vertex, triangle, morph-target, or UV-set count exceeds limits.");
    }
    const std::uint8_t declared_uv_sets = geometry.uv_set_count;
    const bool has_single_uv_set = (geometry.flags & kFlagTextured) != 0U;
    const bool has_multiple_uv_sets = (geometry.flags & kFlagTextured2) != 0U;

    // TEXTURED implies one set for legacy files whose count byte is zero.
    // TEXTURED2 uses the declared count (which may exceed two); when both
    // flags are set, do not truncate a valid 3..8-set geometry to two arrays.
    if (has_multiple_uv_sets) {
        if (declared_uv_sets == 0U && has_single_uv_set) {
            geometry.uv_set_count = 2U;
        } else if (declared_uv_sets < 2U) {
            return geometry_failure(ParseError::InvalidGeometryStruct, structure->payload_offset + 2U,
                                   "TEXTURED2 requires at least two declared texture-coordinate sets.");
        } else {
            geometry.uv_set_count = declared_uv_sets;
        }
    } else if (has_single_uv_set) {
        if (declared_uv_sets > 1U) {
            return geometry_failure(ParseError::InvalidGeometryStruct, structure->payload_offset + 2U,
                                   "TEXTURED without TEXTURED2 cannot declare multiple texture-coordinate sets.");
        }
        geometry.uv_set_count = 1U;
    } else {
        if (declared_uv_sets != 0U) {
            return geometry_failure(ParseError::InvalidGeometryStruct, structure->payload_offset + 2U,
                                   "Geometry declares texture-coordinate sets without a TEXTURED flag.");
        }
        geometry.uv_set_count = 0U;
    }
    if (geometry.uv_set_count > limits.max_uv_sets) {
        return geometry_failure(ParseError::GeometryLimitExceeded, structure->header_offset,
                               "GEOMETRY UV-set count exceeds configured limits.");
    }
    if (rw_version(structure->library_id) < 0x34000U && !cursor.skip(12U)) {
        return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                               "Legacy GEOMETRY STRUCT preamble is truncated.");
    }

    if (!geometry.native_geometry) {
        std::size_t element_count = 0;
        if ((geometry.flags & kFlagPrelit) != 0U) {
            if (!checked_product(geometry.vertex_count, 4U, element_count) ||
                !cursor.can_read(element_count)) {
                return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                       "Prelit vertex-color array exceeds STRUCT bounds.");
            }
            geometry.vertex_colors_rgba.assign(bytes.begin() + static_cast<std::ptrdiff_t>(cursor.position),
                                                bytes.begin() + static_cast<std::ptrdiff_t>(cursor.position + element_count));
            cursor.position += element_count;
        }
    
        geometry.uv_sets.resize(geometry.uv_set_count);
        for (std::size_t set = 0; set < geometry.uv_sets.size(); ++set) {
            std::size_t float_count = 0;
            std::size_t byte_count = 0;
            if (!checked_product(geometry.vertex_count, 2U, float_count) ||
                !checked_product(float_count, sizeof(float), byte_count) || !cursor.can_read(byte_count)) {
                return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                       "Texture-coordinate array exceeds STRUCT bounds.");
            }
            auto& uv = geometry.uv_sets[set];
            uv.reserve(float_count);
            for (std::size_t i = 0; i < float_count; ++i) {
                float value = 0.0F;
                if (!cursor.read_f32(value)) {
                    return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                           "Texture-coordinate array contains truncated or non-finite values.");
                }
                uv.push_back(value);
            }
        }
    
        geometry.struct_triangles.reserve(geometry.triangle_count);
        for (std::uint32_t i = 0; i < geometry.triangle_count; ++i) {
            std::uint16_t vertex2 = 0, vertex1 = 0, material = 0, vertex3 = 0;
            if (!cursor.read_u16(vertex2) || !cursor.read_u16(vertex1) ||
                !cursor.read_u16(material) || !cursor.read_u16(vertex3)) {
                return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                       "Triangle array exceeds STRUCT bounds.");
            }
            if (vertex1 >= geometry.vertex_count || vertex2 >= geometry.vertex_count ||
                vertex3 >= geometry.vertex_count) {
                return geometry_failure(ParseError::BinMeshIndexOutOfRange, cursor.position - 8U,
                                       "GEOMETRY STRUCT triangle references a vertex outside vertexCount.");
            }
            MeshTriangle triangle;
            triangle.indices[0] = vertex1;
            triangle.indices[1] = vertex2;
            triangle.indices[2] = vertex3;
            triangle.material_index = material;
            geometry.struct_triangles.push_back(triangle);
        }
    
    }

    if (geometry.native_geometry && morph_target_count != 1U) {
        return geometry_failure(ParseError::UnsupportedNativeGeometry, structure->header_offset,
                               "Native geometry with multiple morph targets is not supported yet.");
    }
    geometry.morph_targets.reserve(morph_target_count);
    for (std::uint32_t target_index = 0; target_index < morph_target_count; ++target_index) {
        MorphTarget target;
        for (float& value : target.sphere) {
            if (!cursor.read_f32(value)) {
                return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                       "Morph-target bounding sphere is truncated or non-finite.");
            }
        }
        std::uint32_t has_positions = 0, has_normals = 0;
        if (!cursor.read_u32(has_positions) || !cursor.read_u32(has_normals)) {
            return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                   "Morph-target flags are truncated.");
        }
        if (has_positions > 1U || has_normals > 1U || target.sphere[3] < 0.0F) {
            return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position - 8U,
                                   "Morph-target flags must be boolean and the bounding-sphere radius must be non-negative.");
        }
        target.has_positions = has_positions != 0U;
        target.has_normals = has_normals != 0U;

        if (!geometry.native_geometry) {
            std::size_t float_count = 0;
            std::size_t byte_count = 0;
            if (target.has_positions) {
                if (!checked_product(geometry.vertex_count, 3U, float_count) ||
                    !checked_product(float_count, sizeof(float), byte_count) || !cursor.can_read(byte_count)) {
                    return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                           "Morph-target positions exceed STRUCT bounds.");
                }
                target.positions_xyz.reserve(float_count);
                for (std::size_t i = 0; i < float_count; ++i) {
                    float value = 0.0F;
                    if (!cursor.read_f32(value)) {
                        return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                               "Morph-target positions contain non-finite values.");
                    }
                    target.positions_xyz.push_back(value);
                }
            }
            if (target.has_normals) {
                if (!checked_product(geometry.vertex_count, 3U, float_count) ||
                    !checked_product(float_count, sizeof(float), byte_count) || !cursor.can_read(byte_count)) {
                    return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                           "Morph-target normals exceed STRUCT bounds.");
                }
                target.normals_xyz.reserve(float_count);
                for (std::size_t i = 0; i < float_count; ++i) {
                    float value = 0.0F;
                    if (!cursor.read_f32(value)) {
                        return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                                               "Morph-target normals contain non-finite values.");
                    }
                    target.normals_xyz.push_back(value);
                }
            }
        }
        geometry.morph_targets.push_back(std::move(target));
    }

    if (cursor.position != cursor.end) {
        return geometry_failure(ParseError::InvalidGeometryStruct, cursor.position,
                               "GEOMETRY STRUCT contains unconsumed or unsupported payload bytes.");
    }

    // BinMesh is a plugin child of the GEOMETRY EXTENSION. Its indices are the
    // material-split render topology and take precedence over STRUCT triangles.
    const Chunk* bin_mesh = nullptr;
    for (const Chunk& child : geometry_chunk.children) {
        if (child.type == kChunkExtension) {
            for (const Chunk& plugin : child.children) {
                if (plugin.type == kChunkBinMesh) {
                    if (bin_mesh != nullptr) {
                        return geometry_failure(ParseError::InvalidBinMesh, plugin.header_offset,
                                               "GEOMETRY contains multiple BinMesh plugins.");
                    }
                    bin_mesh = &plugin;
                }
            }
        }
    }

    if (bin_mesh != nullptr) {
        geometry.has_bin_mesh = true;
        Cursor mesh_cursor{bytes, 0U, 0U};
        if (!chunk_payload_cursor(*bin_mesh, bytes, mesh_cursor)) {
            return geometry_failure(ParseError::ChunkOutOfBounds, bin_mesh->header_offset,
                                   "BinMesh payload is outside the input buffer.");
        }
        std::uint32_t face_type = 0, split_count = 0, total_indices = 0;
        if (!mesh_cursor.read_u32(face_type) || !mesh_cursor.read_u32(split_count) ||
            !mesh_cursor.read_u32(total_indices) || face_type > 1U ||
            split_count > limits.max_mesh_splits || total_indices > limits.max_indices) {
            return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                   "BinMesh header is invalid or exceeds configured limits.");
        }
        geometry.bin_mesh_face_type = face_type;
        std::size_t minimum_split_headers = 0U;
        if (!checked_product(split_count, 8U, minimum_split_headers) ||
            !mesh_cursor.can_read(minimum_split_headers)) {
            return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                   "BinMesh split headers exceed plugin bounds.");
        }
        geometry.bin_mesh_indices_present =
            (mesh_cursor.end - mesh_cursor.position) > minimum_split_headers;
        const std::size_t index_width = geometry.native_geometry ? 2U : 4U;
        geometry.bin_mesh_splits.reserve(split_count);
        std::size_t declared_indices = 0U;

        // RenderWare stores each split header immediately followed by that
        // split's index array; do not batch all headers ahead of all indices.
        for (std::uint32_t split_index = 0; split_index < split_count; ++split_index) {
            MeshSplit split;
            std::uint32_t index_count = 0U;
            if (!mesh_cursor.read_u32(index_count) ||
                !mesh_cursor.read_u32(split.material_index) ||
                index_count > limits.max_indices - declared_indices) {
                return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                       "BinMesh split index count is invalid.");
            }
            declared_indices += index_count;
            split.declared_index_count = index_count;

            if (geometry.bin_mesh_indices_present) {
                std::size_t index_bytes = 0U;
                if (!checked_product(index_count, index_width, index_bytes) ||
                    !mesh_cursor.can_read(index_bytes)) {
                    return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                           "BinMesh split index array exceeds plugin bounds.");
                }
                split.indices.reserve(index_count);
                for (std::uint32_t i = 0; i < index_count; ++i) {
                    std::uint32_t index = 0U;
                    if (index_width == 2U) {
                        std::uint16_t short_index = 0U;
                        if (!mesh_cursor.read_u16(short_index)) {
                            return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                                   "BinMesh 16-bit index is truncated.");
                        }
                        index = short_index;
                    } else if (!mesh_cursor.read_u32(index)) {
                        return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                               "BinMesh 32-bit index is truncated.");
                    }
                    if (index >= geometry.vertex_count) {
                        return geometry_failure(ParseError::BinMeshIndexOutOfRange,
                                               mesh_cursor.position - index_width,
                                               "BinMesh index references a vertex outside vertexCount.");
                    }
                    split.indices.push_back(index);
                }
            } else if (index_count != 0U && !geometry.native_geometry) {
                return geometry_failure(ParseError::MissingBinMeshData, mesh_cursor.position,
                                       "BinMesh declares indices but its index payload is absent.");
            }
            geometry.bin_mesh_splits.push_back(std::move(split));
        }

        if (declared_indices != total_indices) {
            return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                   "BinMesh totalIndices does not match the sum of split counts.");
        }
        if (!geometry.bin_mesh_indices_present && total_indices != 0U && !geometry.native_geometry) {
            return geometry_failure(ParseError::MissingBinMeshData, mesh_cursor.position,
                                   "BinMesh declares indices but the plugin contains only split headers.");
        }
        if (mesh_cursor.position != mesh_cursor.end) {
            return geometry_failure(ParseError::InvalidBinMesh, mesh_cursor.position,
                                   "BinMesh contains trailing or unaccounted payload bytes.");
        }

        if (geometry.bin_mesh_indices_present) {
            for (const MeshSplit& split : geometry.bin_mesh_splits) {
                if (face_type == 0U) {
                    if (split.indices.size() % 3U != 0U) {
                        return geometry_failure(ParseError::InvalidBinMesh, bin_mesh->header_offset,
                                               "Triangle-list BinMesh split index count is not divisible by three.");
                    }
                    for (std::size_t i = 0; i < split.indices.size(); i += 3U) {
                        if (geometry.bin_mesh_triangles.size() >= limits.max_triangles) {
                            return geometry_failure(ParseError::GeometryLimitExceeded, bin_mesh->header_offset,
                                                   "Decoded BinMesh triangle count exceeds configured limits.");
                        }
                        MeshTriangle triangle;
                        triangle.indices[0] = split.indices[i];
                        triangle.indices[1] = split.indices[i + 1U];
                        triangle.indices[2] = split.indices[i + 2U];
                        triangle.material_index = split.material_index;
                        geometry.bin_mesh_triangles.push_back(triangle);
                    }
                } else {
                    for (std::size_t i = 2U; i < split.indices.size(); ++i) {
                        const std::uint32_t a = (i % 2U == 0U) ? split.indices[i - 2U] : split.indices[i - 1U];
                        const std::uint32_t b = (i % 2U == 0U) ? split.indices[i - 1U] : split.indices[i - 2U];
                        const std::uint32_t c = split.indices[i];
                        if (a == b || b == c || a == c) continue;
                        if (geometry.bin_mesh_triangles.size() >= limits.max_triangles) {
                            return geometry_failure(ParseError::GeometryLimitExceeded, bin_mesh->header_offset,
                                                   "Decoded BinMesh triangle count exceeds configured limits.");
                        }
                        MeshTriangle triangle;
                        triangle.indices[0] = a;
                        triangle.indices[1] = b;
                        triangle.indices[2] = c;
                        triangle.material_index = split.material_index;
                        geometry.bin_mesh_triangles.push_back(triangle);
                    }
                }
            }
        }
    }

    if (geometry.native_geometry) {
        result.error = ParseError::UnsupportedNativeGeometry;
        result.error_offset = native_data_plugin != nullptr ? native_data_plugin->header_offset
                                                            : structure->header_offset;
        result.message = "Native Data PLG was identified, but platform-native vertex decoding is not implemented.";
        return result;
    }
    return result;
}

const char* to_string(ParseError error) noexcept {
    switch (error) {
        case ParseError::None: return "None";
        case ParseError::EmptyInput: return "EmptyInput";
        case ParseError::FileTooLarge: return "FileTooLarge";
        case ParseError::TruncatedHeader: return "TruncatedHeader";
        case ParseError::ChunkOutOfBounds: return "ChunkOutOfBounds";
        case ParseError::TooManyChunks: return "TooManyChunks";
        case ParseError::NestingTooDeep: return "NestingTooDeep";
        case ParseError::MissingClump: return "MissingClump";
        case ParseError::MultipleClumps: return "MultipleClumps";
        case ParseError::InvalidLimits: return "InvalidLimits";
        case ParseError::MissingGeometryStruct: return "MissingGeometryStruct";
        case ParseError::DuplicateGeometryStruct: return "DuplicateGeometryStruct";
        case ParseError::InvalidNativeDataPlugin: return "InvalidNativeDataPlugin";
        case ParseError::UnsupportedNativeGeometry: return "UnsupportedNativeGeometry";
        case ParseError::InvalidGeometryStruct: return "InvalidGeometryStruct";
        case ParseError::GeometryLimitExceeded: return "GeometryLimitExceeded";
        case ParseError::MissingBinMeshData: return "MissingBinMeshData";
        case ParseError::InvalidBinMesh: return "InvalidBinMesh";
        case ParseError::BinMeshIndexOutOfRange: return "BinMeshIndexOutOfRange";
    }
    return "Unknown";
}

}  // namespace colgen::dff
