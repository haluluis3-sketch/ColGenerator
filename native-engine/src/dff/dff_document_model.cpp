#include "colgen/dff/dff_document_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <utility>

namespace colgen::dff {
namespace {

constexpr std::uint32_t kStruct = 1U;
constexpr std::uint32_t kExtension = 3U;
constexpr std::uint32_t kCamera = 5U;
constexpr std::uint32_t kTexture = 6U;
constexpr std::uint32_t kString = 2U;
constexpr std::uint32_t kMaterial = 7U;
constexpr std::uint32_t kMaterialList = 8U;
constexpr std::uint32_t kFrameList = 14U;
constexpr std::uint32_t kGeometry = 15U;
constexpr std::uint32_t kClump = 16U;
constexpr std::uint32_t kLight = 18U;
constexpr std::uint32_t kAtomic = 20U;
constexpr std::uint32_t kGeometryList = 26U;

struct Reader {
    std::span<const std::uint8_t> bytes;
    std::size_t pos = 0;
    std::size_t end = 0;

    bool can(std::size_t n) const noexcept { return pos <= end && n <= end - pos; }
    bool u32(std::uint32_t& v) {
        if (!can(4U)) return false;
        v = static_cast<std::uint32_t>(bytes[pos]) |
            (static_cast<std::uint32_t>(bytes[pos + 1U]) << 8U) |
            (static_cast<std::uint32_t>(bytes[pos + 2U]) << 16U) |
            (static_cast<std::uint32_t>(bytes[pos + 3U]) << 24U);
        pos += 4U;
        return true;
    }
    bool i32(std::int32_t& v) {
        std::uint32_t raw = 0;
        if (!u32(raw)) return false;
        std::memcpy(&v, &raw, sizeof(v));
        return true;
    }
    bool raw_f32(float& v, std::uint32_t* raw_value = nullptr) {
        std::uint32_t raw = 0;
        if (!u32(raw)) return false;
        std::memcpy(&v, &raw, sizeof(v));
        if (raw_value != nullptr) *raw_value = raw;
        return true;
    }
    bool f32(float& v) {
        return raw_f32(v) && std::isfinite(v);
    }
    bool skip(std::size_t n) {
        if (!can(n)) return false;
        pos += n;
        return true;
    }
};

bool payload(const Chunk& chunk, std::span<const std::uint8_t> bytes, Reader& reader) {
    if (chunk.payload_offset > chunk.end_offset || chunk.end_offset > bytes.size() ||
        chunk.end_offset - chunk.payload_offset != chunk.length) return false;
    reader = Reader{bytes, chunk.payload_offset, chunk.end_offset};
    return true;
}

const Chunk* unique_child(const Chunk& parent, std::uint32_t type, bool& duplicate) {
    const Chunk* found = nullptr;
    for (const Chunk& child : parent.children) {
        if (child.type != type) continue;
        if (found != nullptr) duplicate = true;
        found = &child;
    }
    return found;
}

std::uint32_t rw_version(std::uint32_t library_id) noexcept {
    if ((library_id & 0xFFFF0000U) != 0U) {
        return ((library_id >> 14U) & 0x3FF00U) |
               ((library_id >> 16U) & 0x3FU) | 0x30000U;
    }
    return library_id << 8U;
}

bool read_frame_attachment(const Chunk& structure, std::span<const std::uint8_t> bytes,
                           std::uint32_t& frame_index) {
    Reader r{bytes};
    return structure.type == kStruct && structure.length == 4U &&
           payload(structure, bytes, r) && r.u32(frame_index) && r.pos == r.end;
}

bool validate_light_chunk(const Chunk& light, std::span<const std::uint8_t> bytes) {
    if (light.type != kLight) return false;
    bool duplicate = false;
    const Chunk* structure = unique_child(light, kStruct, duplicate);
    if (duplicate || structure == nullptr || structure->length != 24U) return false;
    duplicate = false;
    const Chunk* extension = unique_child(light, kExtension, duplicate);
    if (duplicate || extension == nullptr) return false;
    for (const Chunk& child : light.children) {
        if (child.type != kStruct && child.type != kExtension) return false;
    }

    Reader r{bytes};
    if (!payload(*structure, bytes, r)) return false;
    float radius = 0.0F, red = 0.0F, green = 0.0F, blue = 0.0F, minus_cos_angle = 0.0F;
    std::uint32_t type_flags = 0;
    return r.f32(radius) && r.f32(red) && r.f32(green) && r.f32(blue) &&
           r.f32(minus_cos_angle) && r.u32(type_flags) && r.pos == r.end;
}

bool validate_camera_chunk(const Chunk& camera, std::span<const std::uint8_t> bytes) {
    if (camera.type != kCamera) return false;
    bool duplicate = false;
    const Chunk* structure = unique_child(camera, kStruct, duplicate);
    if (duplicate || structure == nullptr || structure->length != 32U) return false;
    duplicate = false;
    const Chunk* extension = unique_child(camera, kExtension, duplicate);
    if (duplicate || extension == nullptr) return false;
    for (const Chunk& child : camera.children) {
        if (child.type != kStruct && child.type != kExtension) return false;
    }

    Reader r{bytes};
    if (!payload(*structure, bytes, r)) return false;
    for (unsigned i = 0; i < 7U; ++i) {
        float value = 0.0F;
        if (!r.f32(value)) return false;
    }
    std::uint32_t projection = 0;
    return r.u32(projection) && r.pos == r.end && (projection == 1U || projection == 2U);
}

DocumentResult fail(DocumentError error, std::size_t offset, const char* message) {
    DocumentResult result;
    result.error = error;
    result.error_offset = offset;
    result.message = message;
    return result;
}

bool validate_frame_hierarchy(const std::vector<Frame>& frames, std::size_t& bad_index,
                              bool& cycle) {
    std::vector<std::uint8_t> state(frames.size(), 0U);
    for (std::size_t start = 0; start < frames.size(); ++start) {
        if (state[start] != 0U) continue;
        std::vector<std::size_t> path;
        std::size_t current = start;
        while (true) {
            if (state[current] == 2U) break;
            if (state[current] == 1U) {
                bad_index = current;
                cycle = true;
                return false;
            }
            state[current] = 1U;
            path.push_back(current);
            const std::int32_t parent = frames[current].parent_index;
            if (parent == -1) break;
            if (parent < 0 || static_cast<std::size_t>(parent) >= frames.size()) {
                bad_index = current;
                return false;
            }
            current = static_cast<std::size_t>(parent);
        }
        for (const std::size_t index : path) state[index] = 2U;
    }
    return true;
}

bool read_string_chunk(const Chunk& string_chunk, std::span<const std::uint8_t> bytes,
                       std::string& value) {
    if (string_chunk.type != kString || string_chunk.length > 4096U) return false;
    Reader reader{bytes};
    if (!payload(string_chunk, bytes, reader)) return false;
    if (reader.pos == reader.end) {
        value.clear();
        return true;
    }
    const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(reader.pos);
    const auto end = bytes.begin() + static_cast<std::ptrdiff_t>(reader.end);
    const auto terminator = std::find(begin, end, std::uint8_t{0U});
    if (terminator == end) return false;
    if (!std::all_of(terminator, end, [](std::uint8_t byte) { return byte == 0U; })) return false;
    value.assign(reinterpret_cast<const char*>(bytes.data() + reader.pos),
                 static_cast<std::size_t>(terminator - begin));
    return true;
}

bool read_texture(const Chunk& texture_chunk, std::span<const std::uint8_t> bytes,
                  std::uint32_t& filter_addressing, std::string& texture_name,
                  std::string& texture_mask_name) {
    if (texture_chunk.type != kTexture) return false;
    bool duplicate = false;
    const Chunk* structure = unique_child(texture_chunk, kStruct, duplicate);
    if (duplicate || structure == nullptr) return false;
    Reader reader{bytes};
    if (!payload(*structure, bytes, reader) || !reader.u32(filter_addressing) ||
        reader.pos != reader.end) return false;

    std::vector<const Chunk*> strings;
    bool extension_seen = false;
    for (const Chunk& child : texture_chunk.children) {
        if (child.type == kStruct) continue;
        if (child.type == kString) {
            strings.push_back(&child);
        } else if (child.type == kExtension) {
            if (extension_seen) return false;
            extension_seen = true;
        } else {
            return false;
        }
    }
    if (strings.size() != 2U) return false;
    return read_string_chunk(*strings[0], bytes, texture_name) &&
           read_string_chunk(*strings[1], bytes, texture_mask_name);
}

bool read_material(const Chunk& chunk, std::span<const std::uint8_t> bytes, Material& material) {
    if (chunk.type != kMaterial) return false;
    bool duplicate = false;
    const Chunk* structure = unique_child(chunk, kStruct, duplicate);
    if (duplicate || structure == nullptr) return false;
    Reader r{bytes};
    if (!payload(*structure, bytes, r)) return false;
    std::uint32_t textured = 0;
    if (!r.u32(material.flags)) return false;
    for (std::uint8_t& channel : material.color_rgba) {
        if (!r.can(1U)) return false;
        channel = bytes[r.pos++];
    }
    if (!r.u32(material.reserved) || !r.u32(textured) || textured > 1U ||
        !r.f32(material.ambient) || !r.f32(material.specular) ||
        !r.f32(material.diffuse) || r.pos != r.end) return false;
    material.textured_marker = textured;
    material.textured = textured != 0U;

    bool texture_seen = false;
    bool extension_seen = false;
    for (const Chunk& child : chunk.children) {
        if (child.type == kStruct) continue;
        if (child.type == kTexture) {
            if (texture_seen || !read_texture(child, bytes, material.texture_filter_addressing,
                                               material.texture_name, material.texture_mask_name)) return false;
            texture_seen = true;
        } else if (child.type == kExtension) {
            if (extension_seen) return false;
            extension_seen = true;
        } else {
            return false;
        }
    }
    // RenderWare's Material STRUCT textured marker and child chunk presence
    // describe the same optional field. Inconsistent metadata is malformed.
    return texture_seen == material.textured;
}

bool resolve_material_list(const Chunk& geometry_chunk, std::span<const std::uint8_t> bytes,
                           std::size_t limit, GeometryDocument& output,
                           DocumentError& error, std::size_t& error_offset) {
    bool duplicate = false;
    const Chunk* list = unique_child(geometry_chunk, kMaterialList, duplicate);
    if (duplicate) {
        error = DocumentError::InvalidMaterialList;
        error_offset = geometry_chunk.header_offset;
        return false;
    }
    if (list == nullptr) return true;

    const Chunk* structure = nullptr;
    std::vector<const Chunk*> material_chunks;
    for (const Chunk& child : list->children) {
        if (child.type == kStruct) {
            if (structure != nullptr) {
                error = DocumentError::InvalidMaterialList;
                error_offset = child.header_offset;
                return false;
            }
            structure = &child;
        } else if (child.type == kMaterial) {
            material_chunks.push_back(&child);
        } else {
            error = DocumentError::InvalidMaterialList;
            error_offset = child.header_offset;
            return false;
        }
    }
    if (structure == nullptr) {
        error = DocumentError::InvalidMaterialList;
        error_offset = list->header_offset;
        return false;
    }

    Reader r{bytes};
    std::uint32_t count = 0;
    if (!payload(*structure, bytes, r) || !r.u32(count) ||
        count > limit || static_cast<std::size_t>(count) > (r.end - r.pos) / 4U ||
        !r.can(static_cast<std::size_t>(count) * 4U) ||
        r.pos + static_cast<std::size_t>(count) * 4U != r.end) {
        error = DocumentError::InvalidMaterialList;
        error_offset = structure->header_offset;
        return false;
    }

    output.materials.reserve(count);
    output.material_definitions.reserve(count);
    output.material_definition_for_slot.reserve(count);
    std::size_t new_material_cursor = 0;
    for (std::uint32_t slot = 0; slot < count; ++slot) {
        std::int32_t reference = 0;
        if (!r.i32(reference)) {
            error = DocumentError::InvalidMaterialList;
            error_offset = r.pos;
            return false;
        }
        if (reference == -1) {
            if (new_material_cursor >= material_chunks.size()) {
                error = DocumentError::InvalidMaterialList;
                error_offset = list->header_offset;
                return false;
            }
            Material material;
            if (!read_material(*material_chunks[new_material_cursor], bytes, material)) {
                error = DocumentError::InvalidMaterialList;
                error_offset = material_chunks[new_material_cursor]->header_offset;
                return false;
            }
            const auto definition_index = static_cast<std::uint32_t>(output.material_definitions.size());
            output.material_definitions.push_back(material);
            output.material_definition_for_slot.push_back(definition_index);
            output.materials.push_back(material);
            ++new_material_cursor;
        } else {
            if (reference < 0 || static_cast<std::size_t>(reference) >= output.materials.size()) {
                error = DocumentError::MaterialReferenceOutOfRange;
                error_offset = structure->header_offset;
                return false;
            }
            const std::uint32_t canonical_definition =
                output.material_definition_for_slot[static_cast<std::size_t>(reference)];
            output.material_definition_for_slot.push_back(canonical_definition);
            output.materials.push_back(output.material_definitions[canonical_definition]);
        }
    }
    if (new_material_cursor != material_chunks.size()) {
        error = DocumentError::InvalidMaterialList;
        error_offset = list->header_offset;
        return false;
    }
    return true;
}

bool bind_geometry_materials(GeometryDocument& geometry, std::size_t& bad_material) {
    const auto bind = [&](std::uint32_t slot, std::vector<MaterialBinding>& output) {
        if (slot >= geometry.material_definition_for_slot.size()) {
            bad_material = slot;
            return false;
        }
        output.push_back(MaterialBinding{slot, geometry.material_definition_for_slot[slot]});
        return true;
    };
    geometry.struct_triangle_material_bindings.reserve(geometry.data.struct_triangles.size());
    for (const MeshTriangle& triangle : geometry.data.struct_triangles) {
        if (!bind(triangle.material_index, geometry.struct_triangle_material_bindings)) return false;
    }
    geometry.bin_mesh_split_material_bindings.reserve(geometry.data.bin_mesh_splits.size());
    for (const MeshSplit& split : geometry.data.bin_mesh_splits) {
        if (!bind(split.material_index, geometry.bin_mesh_split_material_bindings)) return false;
    }
    geometry.bin_mesh_triangle_material_bindings.reserve(geometry.data.bin_mesh_triangles.size());
    for (const MeshTriangle& triangle : geometry.data.bin_mesh_triangles) {
        if (!bind(triangle.material_index, geometry.bin_mesh_triangle_material_bindings)) return false;
    }
    return true;
}

}  // namespace

DocumentResult decode_dff_document(const Chunk& clump_chunk,
                                   std::span<const std::uint8_t> bytes,
                                   const GeometryLimits& geometry_limits,
                                   const DocumentLimits& document_limits) {
    if (clump_chunk.type != kClump) {
        return fail(DocumentError::InvalidClumpStruct, clump_chunk.header_offset,
                    "Document root is not a CLUMP chunk.");
    }
    if (document_limits.max_frames == 0U || document_limits.max_geometries == 0U ||
        document_limits.max_atomics == 0U || document_limits.max_lights == 0U ||
        document_limits.max_cameras == 0U || document_limits.max_materials_per_geometry == 0U) {
        return fail(DocumentError::InvalidClumpStruct, clump_chunk.header_offset,
                    "DFF document limits must be non-zero.");
    }

    const std::vector<Chunk>& root_children = clump_chunk.children;
    if (root_children.empty() || root_children.front().type != kStruct) {
        return fail(DocumentError::InvalidClumpStruct, clump_chunk.header_offset,
                    "CLUMP must begin with its primary STRUCT chunk.");
    }
    const Chunk* clump_struct = &root_children.front();
    Reader clump_reader{bytes};
    std::uint32_t atomic_count = 0, light_count = 0, camera_count = 0;
    const bool has_light_camera_counts = rw_version(clump_struct->library_id) > 0x33000U;
    if (!payload(*clump_struct, bytes, clump_reader) ||
        !clump_reader.u32(atomic_count) ||
        (has_light_camera_counts &&
         (!clump_reader.u32(light_count) || !clump_reader.u32(camera_count))) ||
        clump_reader.pos != clump_reader.end ||
        atomic_count > document_limits.max_atomics ||
        light_count > document_limits.max_lights ||
        camera_count > document_limits.max_cameras) {
        return fail(DocumentError::InvalidClumpStruct, clump_struct->header_offset,
                    "CLUMP STRUCT fields are truncated, have trailing bytes, or exceed limits.");
    }

    // RenderWare serializes each clump-owned object in sequence. Atomics are
    // direct ATOMIC chunks. Every light/camera is a STRUCT(frame index) followed
    // by its LIGHT/CAMERA object chunk; those attachment STRUCT chunks are not
    // additional clump headers.
    std::size_t root_cursor = 1U;
    if (root_cursor >= root_children.size() || root_children[root_cursor].type != kFrameList) {
        return fail(DocumentError::MissingFrameList, clump_chunk.header_offset,
                    "CLUMP has no FRAMELIST immediately after its primary STRUCT.");
    }
    const Chunk* frame_list = &root_children[root_cursor++];
    if (root_cursor >= root_children.size() || root_children[root_cursor].type != kGeometryList) {
        return fail(DocumentError::MissingGeometryList, clump_chunk.header_offset,
                    "CLUMP has no GEOMETRYLIST after FRAMELIST.");
    }
    const Chunk* geometry_list = &root_children[root_cursor++];

    std::vector<const Chunk*> atomic_chunks;
    atomic_chunks.reserve(atomic_count);
    for (std::uint32_t i = 0; i < atomic_count; ++i) {
        if (root_cursor >= root_children.size() || root_children[root_cursor].type != kAtomic) {
            return fail(DocumentError::AtomicCountMismatch,
                        root_cursor < root_children.size() ? root_children[root_cursor].header_offset :
                                                             clump_chunk.end_offset,
                        "CLUMP atomic count does not match the ordered ATOMIC chunks.");
        }
        atomic_chunks.push_back(&root_children[root_cursor++]);
    }

    std::vector<std::pair<std::uint32_t, std::size_t>> light_frame_refs;
    light_frame_refs.reserve(light_count);
    for (std::uint32_t i = 0; i < light_count; ++i) {
        if (root_cursor >= root_children.size()) {
            return fail(DocumentError::InvalidClumpObjectSequence, clump_chunk.end_offset,
                        "CLUMP is missing a light frame-reference STRUCT.");
        }
        const Chunk& frame_ref = root_children[root_cursor++];
        std::uint32_t frame_index = 0;
        if (!read_frame_attachment(frame_ref, bytes, frame_index)) {
            return fail(DocumentError::InvalidClumpObjectSequence, frame_ref.header_offset,
                        "Each CLUMP light must begin with a 4-byte STRUCT frame reference.");
        }
        if (root_cursor >= root_children.size() ||
            !validate_light_chunk(root_children[root_cursor], bytes)) {
            return fail(DocumentError::InvalidLight,
                        root_cursor < root_children.size() ? root_children[root_cursor].header_offset :
                                                             clump_chunk.end_offset,
                        "CLUMP light is missing or its LIGHT STRUCT/EXTENSION is invalid.");
        }
        ++root_cursor;
        light_frame_refs.emplace_back(frame_index, frame_ref.header_offset);
    }

    std::vector<std::pair<std::uint32_t, std::size_t>> camera_frame_refs;
    camera_frame_refs.reserve(camera_count);
    for (std::uint32_t i = 0; i < camera_count; ++i) {
        if (root_cursor >= root_children.size()) {
            return fail(DocumentError::InvalidClumpObjectSequence, clump_chunk.end_offset,
                        "CLUMP is missing a camera frame-reference STRUCT.");
        }
        const Chunk& frame_ref = root_children[root_cursor++];
        std::uint32_t frame_index = 0;
        if (!read_frame_attachment(frame_ref, bytes, frame_index)) {
            return fail(DocumentError::InvalidClumpObjectSequence, frame_ref.header_offset,
                        "Each CLUMP camera must begin with a 4-byte STRUCT frame reference.");
        }
        if (root_cursor >= root_children.size() ||
            !validate_camera_chunk(root_children[root_cursor], bytes)) {
            return fail(DocumentError::InvalidCamera,
                        root_cursor < root_children.size() ? root_children[root_cursor].header_offset :
                                                             clump_chunk.end_offset,
                        "CLUMP camera is missing or its CAMERA STRUCT/EXTENSION is invalid.");
        }
        ++root_cursor;
        camera_frame_refs.emplace_back(frame_index, frame_ref.header_offset);
    }

    // A clump-level EXTENSION is the only trailing child accepted after its
    // atomics, lights and cameras. Unknown direct children must not be skipped.
    if (root_cursor < root_children.size()) {
        if (root_cursor + 1U != root_children.size() ||
            root_children[root_cursor].type != kExtension) {
            return fail(DocumentError::InvalidClumpObjectSequence,
                        root_children[root_cursor].header_offset,
                        "Unexpected CLUMP child after its declared ATOMIC/LIGHT/CAMERA objects.");
        }
    }

    DocumentResult result;
    Reader frame_reader{bytes};
    bool frame_struct_duplicate = false;
    const Chunk* frame_struct = unique_child(*frame_list, kStruct, frame_struct_duplicate);
    std::uint32_t frame_count = 0;
    if (frame_struct_duplicate || frame_struct == nullptr ||
        !payload(*frame_struct, bytes, frame_reader) ||
        !frame_reader.u32(frame_count) || frame_count > document_limits.max_frames ||
        static_cast<std::size_t>(frame_count) > (frame_reader.end - frame_reader.pos) / 56U ||
        !frame_reader.can(static_cast<std::size_t>(frame_count) * 56U) ||
        frame_reader.pos + static_cast<std::size_t>(frame_count) * 56U != frame_reader.end) {
        return fail(DocumentError::InvalidFrameList, frame_list->header_offset,
                    "FRAMELIST STRUCT count or frame records are invalid.");
    }

    result.document.frames.reserve(frame_count);
    for (std::uint32_t i = 0; i < frame_count; ++i) {
        Frame frame;
        const std::array<float*, 12> transform_values{
            &frame.right[0], &frame.right[1], &frame.right[2],
            &frame.up[0], &frame.up[1], &frame.up[2],
            &frame.at[0], &frame.at[1], &frame.at[2],
            &frame.position[0], &frame.position[1], &frame.position[2]
        };
        for (std::uint32_t component = 0; component < transform_values.size(); ++component) {
            std::uint32_t raw = 0U;
            if (!frame_reader.raw_f32(*transform_values[component], &raw)) {
                return fail(DocumentError::InvalidFrameList, frame_reader.pos,
                            "Frame transform record is truncated.");
            }
            if (!std::isfinite(*transform_values[component]) && frame.transform_finite) {
                frame.transform_finite = false;
                frame.first_non_finite_component = component;
                frame.first_non_finite_bits = raw;
            }
        }
        if (!frame_reader.i32(frame.parent_index) || !frame_reader.u32(frame.flags))
            return fail(DocumentError::InvalidFrameList, frame_reader.pos, "Frame parent/flags are truncated.");
        result.document.frames.push_back(frame);
    }

    for (const auto& [frame_index, offset] : light_frame_refs) {
        if (frame_index >= result.document.frames.size()) {
            return fail(DocumentError::ClumpObjectFrameOutOfRange, offset,
                        "CLUMP LIGHT frame reference is outside FRAMELIST.");
        }
        result.document.light_frame_indices.push_back(frame_index);
    }
    for (const auto& [frame_index, offset] : camera_frame_refs) {
        if (frame_index >= result.document.frames.size()) {
            return fail(DocumentError::ClumpObjectFrameOutOfRange, offset,
                        "CLUMP CAMERA frame reference is outside FRAMELIST.");
        }
        result.document.camera_frame_indices.push_back(frame_index);
    }

    std::size_t bad_frame = 0;
    bool cycle = false;
    if (!validate_frame_hierarchy(result.document.frames, bad_frame, cycle)) {
        if (cycle) return fail(DocumentError::FrameHierarchyCycle, frame_struct->payload_offset + 4U + bad_frame * 56U,
                               "FRAMELIST parent references contain a cycle.");
        return fail(DocumentError::FrameParentOutOfRange, frame_struct->payload_offset + 4U + bad_frame * 56U + 48U,
                    "FRAMELIST parent index is outside the frame array.");
    }

    Reader geometry_reader{bytes};
    bool geometry_struct_duplicate = false;
    const Chunk* geometry_struct = unique_child(*geometry_list, kStruct, geometry_struct_duplicate);
    std::uint32_t geometry_count = 0;
    if (geometry_struct_duplicate || geometry_struct == nullptr ||
        !payload(*geometry_struct, bytes, geometry_reader) ||
        !geometry_reader.u32(geometry_count) || geometry_count > document_limits.max_geometries ||
        geometry_reader.pos != geometry_reader.end) {
        return fail(DocumentError::InvalidGeometryList, geometry_list->header_offset,
                    "GEOMETRYLIST STRUCT count is invalid.");
    }
    std::vector<const Chunk*> geometry_chunks;
    for (const Chunk& child : geometry_list->children) {
        if (child.type == kGeometry) geometry_chunks.push_back(&child);
    }
    if (geometry_chunks.size() != geometry_count) {
        return fail(DocumentError::InvalidGeometryList, geometry_list->header_offset,
                    "GEOMETRYLIST count does not match its GEOMETRY children.");
    }

    result.document.geometries.reserve(geometry_count);
    for (const Chunk* geometry_chunk : geometry_chunks) {
        GeometryDocument geometry;
        GeometryResult decoded = decode_geometry(*geometry_chunk, bytes, geometry_limits);
        geometry.data = std::move(decoded.geometry);
        geometry.geometry_error = decoded.error;
        geometry.geometry_message = std::move(decoded.message);
        if (!decoded.ok() && decoded.error != ParseError::UnsupportedNativeGeometry) {
            return fail(DocumentError::InvalidGeometryList, decoded.error_offset,
                        "A GEOMETRY payload failed structural decoding.");
        }
        DocumentError material_error = DocumentError::None;
        std::size_t material_error_offset = geometry_chunk->header_offset;
        if (!resolve_material_list(*geometry_chunk, bytes, document_limits.max_materials_per_geometry,
                                   geometry, material_error, material_error_offset)) {
            return fail(material_error, material_error_offset, "GEOMETRY MaterialList could not be resolved.");
        }
        std::size_t bad_material = 0;
        if (!bind_geometry_materials(geometry, bad_material)) {
            return fail(DocumentError::MaterialIndexOutOfRange, geometry_chunk->header_offset,
                        "GEOMETRY triangle or BinMesh split references a missing material slot.");
        }
        result.document.geometries.push_back(std::move(geometry));
    }

    result.document.atomics.reserve(atomic_chunks.size());
    for (const Chunk* atomic_chunk : atomic_chunks) {
        bool atomic_struct_duplicate = false;
        const Chunk* atomic_struct = unique_child(*atomic_chunk, kStruct, atomic_struct_duplicate);
        Reader atomic_reader{bytes};
        Atomic atomic;
        if (atomic_struct_duplicate || atomic_struct == nullptr ||
            !payload(*atomic_struct, bytes, atomic_reader) ||
            !atomic_reader.u32(atomic.frame_index) || !atomic_reader.u32(atomic.geometry_index) ||
            !atomic_reader.u32(atomic.flags) || !atomic_reader.u32(atomic.reserved) ||
            atomic_reader.pos != atomic_reader.end) {
            return fail(DocumentError::InvalidAtomic, atomic_chunk->header_offset,
                        "ATOMIC STRUCT must contain exactly four 32-bit fields.");
        }
        if (atomic.frame_index >= result.document.frames.size()) {
            return fail(DocumentError::AtomicFrameOutOfRange, atomic_struct->payload_offset,
                        "ATOMIC frameIndex is outside FRAMELIST.");
        }
        if (atomic.geometry_index >= result.document.geometries.size()) {
            return fail(DocumentError::AtomicGeometryOutOfRange, atomic_struct->payload_offset + 4U,
                        "ATOMIC geometryIndex is outside GEOMETRYLIST.");
        }
        result.document.atomics.push_back(atomic);
    }
    return result;
}

const char* to_string(DocumentError error) noexcept {
    switch (error) {
        case DocumentError::None: return "None";
        case DocumentError::InvalidClumpStruct: return "InvalidClumpStruct";
        case DocumentError::MissingFrameList: return "MissingFrameList";
        case DocumentError::DuplicateFrameList: return "DuplicateFrameList";
        case DocumentError::InvalidFrameList: return "InvalidFrameList";
        case DocumentError::FrameParentOutOfRange: return "FrameParentOutOfRange";
        case DocumentError::FrameHierarchyCycle: return "FrameHierarchyCycle";
        case DocumentError::MissingGeometryList: return "MissingGeometryList";
        case DocumentError::DuplicateGeometryList: return "DuplicateGeometryList";
        case DocumentError::InvalidGeometryList: return "InvalidGeometryList";
        case DocumentError::InvalidMaterialList: return "InvalidMaterialList";
        case DocumentError::MaterialReferenceOutOfRange: return "MaterialReferenceOutOfRange";
        case DocumentError::MaterialIndexOutOfRange: return "MaterialIndexOutOfRange";
        case DocumentError::AtomicCountMismatch: return "AtomicCountMismatch";
        case DocumentError::InvalidAtomic: return "InvalidAtomic";
        case DocumentError::AtomicFrameOutOfRange: return "AtomicFrameOutOfRange";
        case DocumentError::AtomicGeometryOutOfRange: return "AtomicGeometryOutOfRange";
        case DocumentError::InvalidClumpObjectSequence: return "InvalidClumpObjectSequence";
        case DocumentError::ClumpObjectFrameOutOfRange: return "ClumpObjectFrameOutOfRange";
        case DocumentError::InvalidLight: return "InvalidLight";
        case DocumentError::InvalidCamera: return "InvalidCamera";
    }
    return "Unknown";
}

}  // namespace colgen::dff
