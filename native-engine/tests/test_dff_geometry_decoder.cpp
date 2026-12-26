#include "colgen/dff/dff_chunk_parser.hpp"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {

void append_u16(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
}

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    out.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
}

void append_f32(std::vector<std::uint8_t>& out, float value) {
    append_u32(out, std::bit_cast<std::uint32_t>(value));
}

std::vector<std::uint8_t> chunk(std::uint32_t type, const std::vector<std::uint8_t>& payload) {
    std::vector<std::uint8_t> out;
    append_u32(out, type);
    append_u32(out, static_cast<std::uint32_t>(payload.size()));
    append_u32(out, 0x1803ffffU);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}

void append(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& value) {
    out.insert(out.end(), value.begin(), value.end());
}

std::vector<std::uint8_t> make_geometry_struct() {
    std::vector<std::uint8_t> payload;
    append_u16(payload, 0x1cU);  // TEXTURED | PRELIT | NORMALS
    payload.push_back(0U);    // UV set count
    payload.push_back(0U);    // Non-native geometry
    append_u32(payload, 1U);  // Triangle count
    append_u32(payload, 3U);  // Vertex count
    append_u32(payload, 1U);  // Morph target count

    // Four-byte RGBA prelight color per vertex.
    for (std::uint8_t i = 0; i < 12U; ++i) payload.push_back(i);
    // One UV pair per vertex (TEXTURED flag implies one set).
    const float uvs[] = {0,0, 1,0, 0,1};
    for (float value : uvs) append_f32(payload, value);

    // RenderWare triangle order: vertex2, vertex1, material, vertex3.
    append_u16(payload, 1U);
    append_u16(payload, 0U);
    append_u16(payload, 0U);
    append_u16(payload, 2U);

    // Morph target bounding sphere, positions/normals flags.
    append_f32(payload, 0.0F);
    append_f32(payload, 0.0F);
    append_f32(payload, 0.0F);
    append_f32(payload, 1.0F);
    append_u32(payload, 1U);
    append_u32(payload, 1U);

    const float positions[] = {0,0,0, 1,0,0, 0,1,0};
    const float normals[] = {0,0,1, 0,0,1, 0,0,1};
    for (float value : positions) append_f32(payload, value);
    for (float value : normals) append_f32(payload, value);
    return payload;
}

std::vector<std::uint8_t> make_three_uv_geometry_struct() {
    std::vector<std::uint8_t> payload;
    append_u16(payload, 0x9cU);  // TEXTURED | PRELIT | NORMALS | TEXTURED2
    payload.push_back(3U);       // Three declared UV sets; must not be truncated to two.
    payload.push_back(0U);       // Non-native geometry
    append_u32(payload, 1U);
    append_u32(payload, 3U);
    append_u32(payload, 1U);
    for (std::uint8_t i = 0; i < 12U; ++i) payload.push_back(i);
    for (std::uint32_t set = 0; set < 3U; ++set) {
        const float offset = static_cast<float>(set) * 10.0F;
        const float uvs[] = {offset,0.0F, offset+1.0F,0.0F, offset,1.0F};
        for (float value : uvs) append_f32(payload, value);
    }
    append_u16(payload, 1U);
    append_u16(payload, 0U);
    append_u16(payload, 0U);
    append_u16(payload, 2U);
    for (float value : {0.0F,0.0F,0.0F,1.0F}) append_f32(payload, value);
    append_u32(payload, 1U);
    append_u32(payload, 1U);
    const float positions[] = {0,0,0, 1,0,0, 0,1,0};
    const float normals[] = {0,0,1, 0,0,1, 0,0,1};
    for (float value : positions) append_f32(payload, value);
    for (float value : normals) append_f32(payload, value);
    return payload;
}

std::vector<std::uint8_t> make_bin_mesh(std::uint32_t face_type = 0U) {
    std::vector<std::uint8_t> payload;
    append_u32(payload, face_type);
    append_u32(payload, 1U);  // Split count
    append_u32(payload, 3U);  // Total index count
    append_u32(payload, 3U);  // Indices in split
    append_u32(payload, 0U);  // Material index
    append_u32(payload, 0U);
    append_u32(payload, 1U);
    append_u32(payload, 2U);
    return payload;
}

std::vector<std::uint8_t> make_multi_split_bin_mesh() {
    std::vector<std::uint8_t> payload;
    append_u32(payload, 0U);  // Triangle list
    append_u32(payload, 2U);  // Two splits
    append_u32(payload, 6U);  // Six total indices
    append_u32(payload, 3U);
    append_u32(payload, 4U);  // First split material
    append_u32(payload, 0U);
    append_u32(payload, 1U);
    append_u32(payload, 2U);
    append_u32(payload, 3U);
    append_u32(payload, 7U);  // Second split material
    append_u32(payload, 0U);
    append_u32(payload, 2U);
    append_u32(payload, 1U);
    return payload;
}


std::vector<std::uint8_t> make_native_geometry_struct(std::uint8_t native_marker = 1U) {
    std::vector<std::uint8_t> payload;
    append_u16(payload, 0U);
    payload.push_back(0U);
    payload.push_back(native_marker);  // Native geometry marker
    append_u32(payload, 1U);
    append_u32(payload, 3U);
    append_u32(payload, 1U);
    append_f32(payload, 0.0F);
    append_f32(payload, 0.0F);
    append_f32(payload, 0.0F);
    append_f32(payload, 1.0F);
    append_u32(payload, 1U);
    append_u32(payload, 1U);
    return payload;
}

std::vector<std::uint8_t> make_native_bin_mesh() {
    std::vector<std::uint8_t> payload;
    append_u32(payload, 0U);
    append_u32(payload, 1U);
    append_u32(payload, 3U);
    append_u32(payload, 3U);
    append_u32(payload, 5U);
    append_u16(payload, 0U);
    append_u16(payload, 1U);
    append_u16(payload, 2U);
    return payload;
}

std::vector<std::uint8_t> make_dff(std::uint32_t face_type = 0U) {
    std::vector<std::uint8_t> geometry_payload;
    append(geometry_payload, chunk(1U, make_geometry_struct()));
    append(geometry_payload, chunk(3U, chunk(0x50EU, make_bin_mesh(face_type))));
    const auto geometry = chunk(15U, geometry_payload);
    return chunk(16U, geometry);
}

bool expect(bool condition, const char* message) {
    if (!condition) std::cerr << "FAIL: " << message << '\n';
    return condition;
}

const colgen::dff::Chunk* find_geometry(const colgen::dff::ParseResult& parsed) {
    if (parsed.roots.empty()) return nullptr;
    for (const auto& child : parsed.roots.front().children) {
        if (child.type == 15U) return &child;
    }
    return nullptr;
}

}  // namespace

int main() {
    bool ok = true;
    const auto dff = make_dff();
    const auto parsed = colgen::dff::parse_dff_chunks(dff);
    ok &= expect(parsed.ok(), "geometry fixture chunk tree should parse");
    const auto* geometry_chunk = find_geometry(parsed);
    ok &= expect(geometry_chunk != nullptr, "geometry chunk should be present");

    if (geometry_chunk != nullptr) {
        const auto decoded = colgen::dff::decode_geometry(*geometry_chunk, dff);
        ok &= expect(decoded.ok(), "non-native Geometry STRUCT and BinMesh should decode");
        if (decoded.ok()) {
            const auto& geometry = decoded.geometry;
            ok &= expect(geometry.vertex_count == 3U, "vertex count should be decoded");
            ok &= expect(geometry.triangle_count == 1U, "triangle count should be decoded");
            ok &= expect(geometry.morph_targets.size() == 1U, "one morph target should be decoded");
            ok &= expect(geometry.morph_targets[0].positions_xyz.size() == 9U,
                         "XYZ positions should contain three vertices");
            ok &= expect(geometry.morph_targets[0].normals_xyz.size() == 9U,
                         "XYZ normals should contain three vertices");
            ok &= expect(geometry.uv_sets.size() == 1U && geometry.uv_sets[0].size() == 6U,
                         "one UV set should contain two coordinates per vertex");
            ok &= expect(geometry.vertex_colors_rgba.size() == 12U,
                         "prelit colors should contain four channels per vertex");
            ok &= expect(geometry.struct_triangles.size() == 1U,
                         "STRUCT triangle should be decoded");
            ok &= expect(geometry.struct_triangles[0].indices[0] == 0U &&
                         geometry.struct_triangles[0].indices[1] == 1U &&
                         geometry.struct_triangles[0].indices[2] == 2U,
                         "STRUCT triangle order should be normalized");
            ok &= expect(geometry.has_bin_mesh && geometry.bin_mesh_indices_present,
                         "BinMesh plugin and indices should be decoded");
            ok &= expect(geometry.bin_mesh_splits.size() == 1U &&
                         geometry.bin_mesh_splits[0].material_index == 0U,
                         "BinMesh split material should be retained");
            ok &= expect(geometry.bin_mesh_triangles.size() == 1U &&
                         geometry.bin_mesh_triangles[0].indices[2] == 2U,
                         "BinMesh triangle indices should be decoded");
        }
    }

    // TEXTURED2 carries the declared UV set count. Keep all sets (up to
    // the configured capacity) instead of silently decoding only the first two.
    std::vector<std::uint8_t> three_uv_geometry_payload;
    append(three_uv_geometry_payload, chunk(1U, make_three_uv_geometry_struct()));
    const auto three_uv_dff = chunk(16U, chunk(15U, three_uv_geometry_payload));
    const auto three_uv_parsed = colgen::dff::parse_dff_chunks(three_uv_dff);
    const auto* three_uv_chunk = find_geometry(three_uv_parsed);
    if (three_uv_chunk != nullptr) {
        const auto three_uv_decoded = colgen::dff::decode_geometry(*three_uv_chunk, three_uv_dff);
        ok &= expect(three_uv_decoded.ok(), "three declared UV sets should decode");
        if (three_uv_decoded.ok()) {
            ok &= expect(three_uv_decoded.geometry.uv_sets.size() == 3U &&
                         three_uv_decoded.geometry.uv_sets[2].size() == 6U &&
                         three_uv_decoded.geometry.uv_sets[2][0] == 20.0F,
                         "third UV set remains aligned to vertices and preserves its values");
        }
    } else {
        ok &= expect(false, "three-UV geometry chunk should be present");
    }

    // Geometry flag bits above the RenderWare geometry flag mask are
    // reserved/unsupported. Reject them before interpreting payload layout.
    auto invalid_flags_dff = make_dff();
    const auto invalid_flags_tree = colgen::dff::parse_dff_chunks(invalid_flags_dff);
    const auto* invalid_flags_geometry = find_geometry(invalid_flags_tree);
    if (invalid_flags_geometry != nullptr && !invalid_flags_geometry->children.empty()) {
        const auto* structure = &invalid_flags_geometry->children.front();
        invalid_flags_dff[structure->payload_offset + 1U] |= 0x01U;
        const auto invalid_flags = colgen::dff::decode_geometry(
            *invalid_flags_geometry, invalid_flags_dff);
        ok &= expect(invalid_flags.error == colgen::dff::ParseError::InvalidGeometryStruct,
                     "reserved RenderWare Geometry flag bits are rejected");
    } else {
        ok &= expect(false, "Geometry STRUCT is present for reserved-flag regression");
    }

    const auto strip_dff = make_dff(1U);
    const auto strip_parsed = colgen::dff::parse_dff_chunks(strip_dff);
    const auto* strip_chunk = find_geometry(strip_parsed);
    if (strip_chunk != nullptr) {
        const auto strip_decoded = colgen::dff::decode_geometry(*strip_chunk, strip_dff);
        ok &= expect(strip_decoded.ok(), "three-index triangle strip should decode");
        ok &= expect(strip_decoded.geometry.bin_mesh_triangles.size() == 1U,
                     "three-index strip should produce one triangle");
    } else {
        ok &= expect(false, "strip geometry chunk should be present");
    }


    std::vector<std::uint8_t> multi_geometry_payload;
    append(multi_geometry_payload, chunk(1U, make_geometry_struct()));
    append(multi_geometry_payload, chunk(3U, chunk(0x50EU, make_multi_split_bin_mesh())));
    const auto multi_dff = chunk(16U, chunk(15U, multi_geometry_payload));
    const auto multi_parsed = colgen::dff::parse_dff_chunks(multi_dff);
    const auto* multi_chunk = find_geometry(multi_parsed);
    if (multi_chunk != nullptr) {
        const auto multi_decoded = colgen::dff::decode_geometry(*multi_chunk, multi_dff);
        ok &= expect(multi_decoded.ok(), "multi-split BinMesh should decode");
        if (multi_decoded.ok()) {
            ok &= expect(multi_decoded.geometry.bin_mesh_splits.size() == 2U,
                         "two BinMesh splits should remain separate");
            if (multi_decoded.geometry.bin_mesh_splits.size() == 2U) {
                ok &= expect(multi_decoded.geometry.bin_mesh_splits[0].material_index == 4U &&
                             multi_decoded.geometry.bin_mesh_splits[1].material_index == 7U,
                             "each split should retain its own material index");
            }
            ok &= expect(multi_decoded.geometry.bin_mesh_triangles.size() == 2U,
                         "each triangle-list split should produce a triangle");
        }
    } else {
        ok &= expect(false, "multi-split geometry chunk should be present");
    }


    std::vector<std::uint8_t> native_extension_payload;
    append(native_extension_payload, chunk(0x510U, {0x01U, 0x02U, 0x03U, 0x04U}));
    append(native_extension_payload, chunk(0x50EU, make_native_bin_mesh()));
    std::vector<std::uint8_t> native_geometry_payload;
    append(native_geometry_payload, chunk(1U, make_native_geometry_struct()));
    append(native_geometry_payload, chunk(3U, native_extension_payload));
    const auto native_dff = chunk(16U, chunk(15U, native_geometry_payload));
    const auto native_parsed = colgen::dff::parse_dff_chunks(native_dff);
    const auto* native_chunk = find_geometry(native_parsed);
    if (native_chunk != nullptr) {
        const auto native_decoded = colgen::dff::decode_geometry(*native_chunk, native_dff);
        ok &= expect(native_decoded.error == colgen::dff::ParseError::UnsupportedNativeGeometry,
                     "native vertex payload must remain explicitly unsupported");
        ok &= expect(native_decoded.geometry.native_data_plugin_present &&
                     native_decoded.geometry.native_data_plugin_bytes == 4U,
                     "Native Data PLG presence and opaque payload size should be retained");
        ok &= expect(native_decoded.geometry.has_bin_mesh &&
                     native_decoded.geometry.bin_mesh_indices_present,
                     "native BinMesh metadata and 16-bit indices should still be decoded");
        if (!native_decoded.geometry.bin_mesh_splits.empty()) {
            ok &= expect(native_decoded.geometry.bin_mesh_splits[0].indices.size() == 3U &&
                         native_decoded.geometry.bin_mesh_splits[0].material_index == 5U,
                         "native BinMesh split indices and material should be retained");
        } else {
            ok &= expect(false, "native BinMesh split should be retained");
        }
    } else {
        ok &= expect(false, "native geometry chunk should be present");
    }

    // Native marker and Native Data PLG must agree; no platform is guessed.
    std::vector<std::uint8_t> missing_native_plugin_payload;
    append(missing_native_plugin_payload, chunk(1U, make_native_geometry_struct()));
    append(missing_native_plugin_payload, chunk(3U, chunk(0x50EU, make_native_bin_mesh())));
    const auto missing_native_plugin_dff = chunk(16U, chunk(15U, missing_native_plugin_payload));
    const auto missing_native_plugin_tree = colgen::dff::parse_dff_chunks(missing_native_plugin_dff);
    const auto* missing_native_plugin_geometry = find_geometry(missing_native_plugin_tree);
    if (missing_native_plugin_geometry != nullptr) {
        const auto missing_plugin = colgen::dff::decode_geometry(
            *missing_native_plugin_geometry, missing_native_plugin_dff);
        ok &= expect(missing_plugin.error == colgen::dff::ParseError::InvalidNativeDataPlugin,
                     "native Geometry without Native Data PLG is rejected");
    } else {
        ok &= expect(false, "missing Native Data PLG fixture geometry should be present");
    }

    std::vector<std::uint8_t> unexpected_native_extension;
    append(unexpected_native_extension, chunk(0x510U, {0x01U, 0x02U}));
    std::vector<std::uint8_t> unexpected_native_payload;
    append(unexpected_native_payload, chunk(1U, make_geometry_struct()));
    append(unexpected_native_payload, chunk(3U, unexpected_native_extension));
    const auto unexpected_native_dff = chunk(16U, chunk(15U, unexpected_native_payload));
    const auto unexpected_native_tree = colgen::dff::parse_dff_chunks(unexpected_native_dff);
    const auto* unexpected_native_geometry = find_geometry(unexpected_native_tree);
    if (unexpected_native_geometry != nullptr) {
        const auto unexpected_plugin = colgen::dff::decode_geometry(
            *unexpected_native_geometry, unexpected_native_dff);
        ok &= expect(unexpected_plugin.error == colgen::dff::ParseError::InvalidNativeDataPlugin,
                     "non-native Geometry with Native Data PLG is rejected");
    } else {
        ok &= expect(false, "unexpected Native Data PLG fixture geometry should be present");
    }

    std::vector<std::uint8_t> invalid_native_payload;
    append(invalid_native_payload, chunk(1U, make_native_geometry_struct(2U)));
    std::vector<std::uint8_t> invalid_native_extension;
    append(invalid_native_extension, chunk(0x510U, {0x01U}));
    append(invalid_native_payload, chunk(3U, invalid_native_extension));
    const auto invalid_native_dff = chunk(16U, chunk(15U, invalid_native_payload));
    const auto invalid_native_tree = colgen::dff::parse_dff_chunks(invalid_native_dff);
    const auto* invalid_native_geometry = find_geometry(invalid_native_tree);
    if (invalid_native_geometry != nullptr) {
        const auto invalid_native = colgen::dff::decode_geometry(
            *invalid_native_geometry, invalid_native_dff);
        ok &= expect(invalid_native.error == colgen::dff::ParseError::InvalidGeometryStruct,
                     "native Geometry marker other than zero or one is rejected");
    } else {
        ok &= expect(false, "invalid native marker fixture geometry should be present");
    }

    std::vector<std::uint8_t> trailing_struct = make_geometry_struct();
    trailing_struct.push_back(0xa5U);
    std::vector<std::uint8_t> trailing_geometry_payload;
    append(trailing_geometry_payload, chunk(1U, trailing_struct));
    const auto trailing_geometry_dff = chunk(16U, chunk(15U, trailing_geometry_payload));
    const auto trailing_geometry_tree = colgen::dff::parse_dff_chunks(trailing_geometry_dff);
    const auto* trailing_geometry = find_geometry(trailing_geometry_tree);
    if (trailing_geometry != nullptr) {
        const auto trailing_result = colgen::dff::decode_geometry(*trailing_geometry, trailing_geometry_dff);
        ok &= expect(trailing_result.error == colgen::dff::ParseError::InvalidGeometryStruct,
                     "non-native Geometry STRUCT trailing byte is rejected");
    } else {
        ok &= expect(false, "trailing Geometry STRUCT fixture should be present");
    }

    colgen::dff::GeometryLimits tiny_limits;
    tiny_limits.max_vertices = 2U;
    const auto limited = parsed.ok() && geometry_chunk != nullptr
        ? colgen::dff::decode_geometry(*geometry_chunk, dff, tiny_limits)
        : colgen::dff::GeometryResult{};
    ok &= expect(limited.error == colgen::dff::ParseError::GeometryLimitExceeded,
                 "geometry vertex limit should be enforced");

    auto malformed_bin_mesh_payload = make_bin_mesh();
    malformed_bin_mesh_payload[20] = 9U;  // First index is outside vertexCount.
    std::vector<std::uint8_t> malformed_geometry_payload;
    append(malformed_geometry_payload, chunk(1U, make_geometry_struct()));
    append(malformed_geometry_payload, chunk(3U, chunk(0x50EU, malformed_bin_mesh_payload)));
    const auto malformed_dff = chunk(16U, chunk(15U, malformed_geometry_payload));
    const auto malformed_parsed = colgen::dff::parse_dff_chunks(malformed_dff);
    const auto* malformed_chunk = find_geometry(malformed_parsed);
    if (malformed_chunk != nullptr) {
        const auto malformed = colgen::dff::decode_geometry(*malformed_chunk, malformed_dff);
        ok &= expect(malformed.error == colgen::dff::ParseError::BinMeshIndexOutOfRange,
                     "out-of-range BinMesh index should be rejected");
    } else {
        ok &= expect(false, "malformed fixture geometry chunk should be present");
    }

    if (!ok) return EXIT_FAILURE;
    std::cout << "DFF geometry and BinMesh decoder tests passed\n";
    return EXIT_SUCCESS;
}
