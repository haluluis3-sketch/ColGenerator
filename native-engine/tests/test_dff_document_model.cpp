#include "colgen/dff/dff_document_model.hpp"

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;

void u16(Bytes& out, std::uint16_t v) {
    out.push_back(static_cast<std::uint8_t>(v));
    out.push_back(static_cast<std::uint8_t>(v >> 8U));
}
void u32(Bytes& out, std::uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(v >> (i * 8U)));
}
void f32(Bytes& out, float v) { u32(out, std::bit_cast<std::uint32_t>(v)); }
Bytes chunk(std::uint32_t type, const Bytes& payload) {
    Bytes out;
    u32(out, type); u32(out, static_cast<std::uint32_t>(payload.size())); u32(out, 0x1803ffffU);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
void append(Bytes& out, const Bytes& in) { out.insert(out.end(), in.begin(), in.end()); }
bool expect(bool value, const char* message) {
    if (!value) std::cerr << "FAIL: " << message << '\n';
    return value;
}
Bytes frame_raw(std::int32_t parent, std::uint32_t px, std::uint32_t py,
                std::uint32_t pz, std::uint32_t flags) {
    Bytes p;
    for (float v : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F}) f32(p, v);
    u32(p, px); u32(p, py); u32(p, pz);
    u32(p, static_cast<std::uint32_t>(parent)); u32(p, flags);
    return p;
}
Bytes frame(std::int32_t parent) {
    return frame_raw(parent, 0U, 0U, 0U, 0U);
}
Bytes material() {
    Bytes p;
    u32(p, 0U);
    for (std::uint8_t v : {255U,255U,255U,255U}) p.push_back(v);
    u32(p, 0U); u32(p, 0U);
    f32(p, 1.F); f32(p, 1.F); f32(p, 1.F);
    return chunk(7U, chunk(1U, p));
}
Bytes geometry(bool invalid_triangle_material = false, bool invalid_material_reference = false,
               bool invalid_bin_mesh_material = false) {
    Bytes geom_struct;
    u16(geom_struct, 0U); geom_struct.push_back(0U); geom_struct.push_back(0U);
    u32(geom_struct, 1U); u32(geom_struct, 3U); u32(geom_struct, 1U);
    u16(geom_struct, 1U); u16(geom_struct, 0U);
    u16(geom_struct, static_cast<std::uint16_t>(invalid_triangle_material ? 3U : 2U));
    u16(geom_struct, 2U);
    for (int i = 0; i < 4; ++i) f32(geom_struct, 0.F);
    u32(geom_struct, 1U); u32(geom_struct, 0U);
    for (float v : {0.F,0.F,0.F, 1.F,0.F,0.F, 0.F,1.F,0.F}) f32(geom_struct, v);

    Bytes material_list_struct;
    u32(material_list_struct, 3U);
    u32(material_list_struct, 0xffffffffU); // slot 0 defines a new material
    u32(material_list_struct, 0U);          // slot 1 references slot 0
    u32(material_list_struct, invalid_material_reference ? 7U : 1U); // chained reference
    Bytes list_payload;
    append(list_payload, chunk(1U, material_list_struct));
    append(list_payload, material());

    Bytes bin_mesh;
    u32(bin_mesh, 0U); u32(bin_mesh, 1U); u32(bin_mesh, 3U);
    u32(bin_mesh, 3U); u32(bin_mesh, invalid_bin_mesh_material ? 4U : 1U);
    u32(bin_mesh, 0U); u32(bin_mesh, 1U); u32(bin_mesh, 2U);
    Bytes extension_payload;
    append(extension_payload, chunk(0x50EU, bin_mesh));

    Bytes geometry_payload;
    append(geometry_payload, chunk(1U, geom_struct));
    append(geometry_payload, chunk(8U, list_payload));
    append(geometry_payload, chunk(3U, extension_payload));
    return chunk(15U, geometry_payload);
}
Bytes light_chunk() {
    Bytes light_struct;
    f32(light_struct, 200.F);
    f32(light_struct, 1.F); f32(light_struct, 1.F); f32(light_struct, 1.F);
    f32(light_struct, 0.F);
    u32(light_struct, 0x00800003U);
    Bytes light_payload;
    append(light_payload, chunk(1U, light_struct));
    append(light_payload, chunk(3U, {}));
    return chunk(18U, light_payload);
}
Bytes camera_chunk() {
    Bytes camera_struct;
    f32(camera_struct, 1.F); f32(camera_struct, 1.F);
    f32(camera_struct, 0.F); f32(camera_struct, 0.F);
    f32(camera_struct, 0.1F); f32(camera_struct, 1000.F); f32(camera_struct, 5.F);
    u32(camera_struct, 1U);
    Bytes camera_payload;
    append(camera_payload, chunk(1U, camera_struct));
    append(camera_payload, chunk(3U, {}));
    return chunk(5U, camera_payload);
}
Bytes make_clump(bool cycle = false, bool bad_atomic_frame = false,
                 bool invalid_triangle_material = false, bool invalid_material_reference = false,
                 bool invalid_bin_mesh_material = false, std::uint32_t light_count = 0U,
                 std::uint32_t camera_count = 0U, bool bad_attachment_frame = false,
                 bool barrio3b_light_frame_regression = false) {
    Bytes frame_struct;
    if (barrio3b_light_frame_regression) {
        // Reduced structural fixture from barrio3b_lae.dff (SHA-256:
        // 2f85548bf5cc02153fb1cb472963a1f8a67bb6cf22c49f1972a53d4136cd5396).
        // It preserves the real 3-frame/2-Light arrangement and the exact
        // raw position bit patterns, without checking the source asset in.
        u32(frame_struct, 3U);
        append(frame_struct, frame_raw(-1, 0U, 0U, 0U, 0x00020003U));
        append(frame_struct, frame_raw(0, 0xf6184066U, 0x0009c02fU, 0x000c0000U, 3U));
        append(frame_struct, frame_raw(0, 0xffff0000U, 0xffff0000U, 0xffff0000U, 3U));
    } else {
        u32(frame_struct, 2U);
        append(frame_struct, frame(cycle ? 1 : -1));
        append(frame_struct, frame(0));
    }

    Bytes geometry_list_struct;
    u32(geometry_list_struct, 1U);
    Bytes geometry_list_payload;
    append(geometry_list_payload, chunk(1U, geometry_list_struct));
    append(geometry_list_payload, geometry(invalid_triangle_material, invalid_material_reference, invalid_bin_mesh_material));

    Bytes atomic_struct;
    u32(atomic_struct, barrio3b_light_frame_regression ? 0U : (bad_atomic_frame ? 8U : 1U));
    u32(atomic_struct, 0U); u32(atomic_struct, 0U); u32(atomic_struct, 0U);

    Bytes clump_struct;
    u32(clump_struct, 1U); u32(clump_struct, light_count); u32(clump_struct, camera_count);
    Bytes clump_payload;
    append(clump_payload, chunk(1U, clump_struct));
    append(clump_payload, chunk(14U, chunk(1U, frame_struct)));
    append(clump_payload, chunk(26U, geometry_list_payload));
    append(clump_payload, chunk(20U, chunk(1U, atomic_struct)));
    for (std::uint32_t i = 0; i < light_count; ++i) {
        Bytes frame_reference;
        u32(frame_reference, barrio3b_light_frame_regression ? (i + 1U) :
                             (bad_attachment_frame ? 8U : 1U));
        append(clump_payload, chunk(1U, frame_reference));
        append(clump_payload, light_chunk());
    }
    for (std::uint32_t i = 0; i < camera_count; ++i) {
        Bytes frame_reference;
        u32(frame_reference, bad_attachment_frame ? 8U : 0U);
        append(clump_payload, chunk(1U, frame_reference));
        append(clump_payload, camera_chunk());
    }
    append(clump_payload, chunk(3U, {}));
    return chunk(16U, clump_payload);
}
}

int main() {
    bool ok = true;
    const Bytes bytes = make_clump();
    const auto parsed = colgen::dff::parse_dff_chunks(bytes);
    ok &= expect(parsed.ok(), "synthetic DFF chunk tree parses");
    if (parsed.ok()) {
        const auto decoded = colgen::dff::decode_dff_document(parsed.roots.front(), bytes);
        ok &= expect(decoded.ok(), "document model decodes valid DFF");
        if (decoded.ok()) {
            ok &= expect(decoded.document.frames.size() == 2U, "FrameList entries decoded");
            ok &= expect(decoded.document.frames[1].parent_index == 0, "frame parent hierarchy retained");
            ok &= expect(decoded.document.geometries.size() == 1U, "GeometryList decoded");
            ok &= expect(decoded.document.geometries[0].materials.size() == 3U,
                         "MaterialList creates three resolved slots");
            const auto& geometry_doc = decoded.document.geometries[0];
            ok &= expect(geometry_doc.material_definitions.size() == 1U,
                         "reference slots share one canonical material definition");
            ok &= expect(geometry_doc.material_definition_for_slot.size() == 3U &&
                         geometry_doc.material_definition_for_slot[0] == 0U &&
                         geometry_doc.material_definition_for_slot[1] == 0U &&
                         geometry_doc.material_definition_for_slot[2] == 0U,
                         "direct and chained material references resolve to canonical definition");
            ok &= expect(geometry_doc.struct_triangle_material_bindings.size() == 1U &&
                         geometry_doc.struct_triangle_material_bindings[0].material_slot == 2U &&
                         geometry_doc.struct_triangle_material_bindings[0].material_definition == 0U,
                         "STRUCT triangle material slot binds to canonical material");
            ok &= expect(geometry_doc.bin_mesh_split_material_bindings.size() == 1U &&
                         geometry_doc.bin_mesh_split_material_bindings[0].material_slot == 1U &&
                         geometry_doc.bin_mesh_split_material_bindings[0].material_definition == 0U,
                         "BinMesh split material slot binds to canonical material");
            ok &= expect(geometry_doc.bin_mesh_triangle_material_bindings.size() == 1U &&
                         geometry_doc.bin_mesh_triangle_material_bindings[0].material_definition == 0U,
                         "generated BinMesh triangle inherits the split material binding");
            ok &= expect(decoded.document.geometries[0].materials[0].color_rgba[0] == 255U,
                         "material color decoded");
            ok &= expect(decoded.document.atomics.size() == 1U &&
                         decoded.document.atomics[0].frame_index == 1U &&
                         decoded.document.atomics[0].geometry_index == 0U,
                         "Atomic resolves frame and geometry references");
        }
    }

    const Bytes cycle_bytes = make_clump(true, false);
    const auto cycle_tree = colgen::dff::parse_dff_chunks(cycle_bytes);
    if (cycle_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(cycle_tree.roots.front(), cycle_bytes);
        ok &= expect(result.error == colgen::dff::DocumentError::FrameHierarchyCycle,
                     "cyclic frame parent references are rejected");
    }

    const Bytes bad_atomic = make_clump(false, true);
    const auto bad_tree = colgen::dff::parse_dff_chunks(bad_atomic);
    if (bad_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(bad_tree.roots.front(), bad_atomic);
        ok &= expect(result.error == colgen::dff::DocumentError::AtomicFrameOutOfRange,
                     "Atomic frame reference outside FrameList is rejected");
    }

    const Bytes bad_material_reference = make_clump(false, false, false, true);
    const auto bad_material_reference_tree = colgen::dff::parse_dff_chunks(bad_material_reference);
    if (bad_material_reference_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(
            bad_material_reference_tree.roots.front(), bad_material_reference);
        ok &= expect(result.error == colgen::dff::DocumentError::MaterialReferenceOutOfRange,
                     "MaterialList reference to a future/nonexistent slot is rejected");
    }

    const Bytes bad_triangle_material = make_clump(false, false, true, false);
    const auto bad_triangle_material_tree = colgen::dff::parse_dff_chunks(bad_triangle_material);
    if (bad_triangle_material_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(
            bad_triangle_material_tree.roots.front(), bad_triangle_material);
        ok &= expect(result.error == colgen::dff::DocumentError::MaterialIndexOutOfRange,
                     "STRUCT triangle material index outside MaterialList is rejected");
    }

    const Bytes bad_bin_mesh_material = make_clump(false, false, false, false, true);
    const auto bad_bin_mesh_material_tree = colgen::dff::parse_dff_chunks(bad_bin_mesh_material);
    if (bad_bin_mesh_material_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(
            bad_bin_mesh_material_tree.roots.front(), bad_bin_mesh_material);
        ok &= expect(result.error == colgen::dff::DocumentError::MaterialIndexOutOfRange,
                     "BinMesh split material index outside MaterialList is rejected");
    }

    const Bytes attached_objects = make_clump(false, false, false, false, false, 2U, 1U);
    const auto attached_tree = colgen::dff::parse_dff_chunks(attached_objects);
    if (attached_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(attached_tree.roots.front(), attached_objects);
        ok &= expect(result.ok(), "Clump with counted light and camera frame attachments decodes");
        if (result.ok()) {
            ok &= expect(result.document.light_frame_indices.size() == 2U &&
                         result.document.light_frame_indices[0] == 1U &&
                         result.document.light_frame_indices[1] == 1U,
                         "light frame references are retained and range-checked");
            ok &= expect(result.document.camera_frame_indices.size() == 1U &&
                         result.document.camera_frame_indices[0] == 0U,
                         "camera frame reference is retained and range-checked");
        }
    } else {
        ok &= expect(false, "synthetic clump with light/camera chunks parses recursively");
    }

    const Bytes barrio3b_reduced = make_clump(false, false, false, false, false, 2U, 0U, false, true);
    const auto barrio3b_tree = colgen::dff::parse_dff_chunks(barrio3b_reduced);
    ok &= expect(barrio3b_tree.ok(), "reduced barrio3b_lae DFF structure parses");
    if (barrio3b_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(
            barrio3b_tree.roots.front(), barrio3b_reduced);
        ok &= expect(result.ok(),
                     "non-finite Light-only FrameList transforms are retained without rejecting the DFF document");
        if (result.ok()) {
            ok &= expect(result.document.frames.size() == 3U,
                         "barrio3b regression retains all three FrameList records");
            ok &= expect(result.document.atomics.size() == 1U &&
                         result.document.atomics[0].frame_index == 0U,
                         "barrio3b regression Atomic references the valid root frame");
            ok &= expect(result.document.light_frame_indices.size() == 2U &&
                         result.document.light_frame_indices[0] == 1U &&
                         result.document.light_frame_indices[1] == 2U,
                         "barrio3b regression retains both Light attachment references");
            ok &= expect(result.document.frames[1].transform_finite,
                         "large but finite Light frame values are preserved as finite");
            ok &= expect(!result.document.frames[2].transform_finite &&
                         result.document.frames[2].first_non_finite_component == 9U &&
                         result.document.frames[2].first_non_finite_bits == 0xffff0000U &&
                         std::bit_cast<std::uint32_t>(result.document.frames[2].position[0]) == 0xffff0000U,
                         "NaN Light frame position is preserved with its exact component and raw bits");
        }
    }

    const Bytes bad_light_frame = make_clump(false, false, false, false, false, 1U, 0U, true);
    const auto bad_light_tree = colgen::dff::parse_dff_chunks(bad_light_frame);
    if (bad_light_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(bad_light_tree.roots.front(), bad_light_frame);
        ok &= expect(result.error == colgen::dff::DocumentError::ClumpObjectFrameOutOfRange,
                     "light frame reference outside FrameList is rejected");
    }

    const Bytes unexpected_clump_child = [&] {
        Bytes malformed = make_clump();
        // Insert an uncounted 4-byte STRUCT before the trailing clump extension.
        const Bytes extra = chunk(1U, Bytes{0U, 0U, 0U, 0U});
        malformed.insert(malformed.end() - 12, extra.begin(), extra.end());
        const std::uint32_t new_size = static_cast<std::uint32_t>(malformed.size() - 12U);
        for (unsigned i = 0; i < 4U; ++i) malformed[4U + i] = static_cast<std::uint8_t>(new_size >> (i * 8U));
        return malformed;
    }();
    const auto unexpected_tree = colgen::dff::parse_dff_chunks(unexpected_clump_child);
    if (unexpected_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(unexpected_tree.roots.front(), unexpected_clump_child);
        ok &= expect(result.error == colgen::dff::DocumentError::InvalidClumpObjectSequence,
                     "uncounted STRUCT child after declared objects is rejected");
    }

    if (!ok) return EXIT_FAILURE;
    std::cout << "DFF document model tests passed\n";
    return EXIT_SUCCESS;
}
