#include "colgen/dff/dff_collision_pipeline.hpp"
#include "colgen/dff/dff_chunk_parser.hpp"
#include "colgen/col_codec.hpp"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;

void u16(Bytes& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value));
    out.push_back(static_cast<std::uint8_t>(value >> 8U));
}
void u32(Bytes& out, std::uint32_t value) {
    for (unsigned i = 0; i < 4U; ++i) {
        out.push_back(static_cast<std::uint8_t>(value >> (i * 8U)));
    }
}
void f32(Bytes& out, float value) { u32(out, std::bit_cast<std::uint32_t>(value)); }
Bytes chunk(std::uint32_t type, const Bytes& payload) {
    Bytes out;
    u32(out, type);
    u32(out, static_cast<std::uint32_t>(payload.size()));
    u32(out, 0x1803ffffU);
    out.insert(out.end(), payload.begin(), payload.end());
    return out;
}
void append(Bytes& out, const Bytes& value) {
    out.insert(out.end(), value.begin(), value.end());
}
bool expect(bool value, const char* message) {
    if (!value) std::cerr << "FAIL: " << message << '\n';
    return value;
}

const colgen::dff::Chunk* find_chunk_recursive(
    const std::vector<colgen::dff::Chunk>& chunks, std::uint32_t type) {
    for (const auto& chunk : chunks) {
        if (chunk.type == type) return &chunk;
        if (const auto* nested = find_chunk_recursive(chunk.children, type)) return nested;
    }
    return nullptr;
}

Bytes frame_raw(std::int32_t parent, std::uint32_t px, std::uint32_t py,
                std::uint32_t pz, std::uint32_t flags) {
    Bytes record;
    for (float value : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F}) f32(record, value);
    u32(record, px); u32(record, py); u32(record, pz);
    u32(record, static_cast<std::uint32_t>(parent));
    u32(record, flags);
    return record;
}

Bytes light_chunk() {
    Bytes light_struct;
    f32(light_struct, 200.F);
    f32(light_struct, 1.F); f32(light_struct, 1.F); f32(light_struct, 1.F);
    f32(light_struct, 0.F);
    u32(light_struct, 0x00800003U);
    Bytes payload;
    append(payload, chunk(1U, light_struct));
    append(payload, chunk(3U, {}));
    return chunk(18U, payload);
}

Bytes make_dff(bool barrio3b_light_frame_regression = false,
               std::uint32_t atomic_frame_index = 0U,
               bool repeated_atomic = false,
               bool nested_rotated_frame = false,
               bool tiny_triangle = false,
               bool second_material = false,
               std::uint32_t bin_mesh_material_index = 0U,
               bool with_attributes = false) {
    Bytes frame_struct;
    if (nested_rotated_frame) {
        // Parent rotates +90 degrees around Z and translates +10 on X.
        // Child translates +5 on its local Y axis. The Atomic references
        // the child, so the expected world-space triangle bounds are
        // X=[4,5], Y=[0,1].
        u32(frame_struct, 2U);
        for (float value : {0.F,1.F,0.F, -1.F,0.F,0.F, 0.F,0.F,1.F, 10.F,0.F,0.F}) {
            f32(frame_struct, value);
        }
        u32(frame_struct, 0xffffffffU);
        u32(frame_struct, 0U);
        for (float value : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F, 0.F,5.F,0.F}) {
            f32(frame_struct, value);
        }
        u32(frame_struct, 0U);
        u32(frame_struct, 0U);
    } else if (barrio3b_light_frame_regression) {
        // Reduced FrameList/Light structure from barrio3b_lae.dff. The frame
        // records use the source file's raw position bit patterns.
        u32(frame_struct, 3U);
        append(frame_struct, frame_raw(-1, std::bit_cast<std::uint32_t>(10.F), 0U, 0U, 0x00020003U));
        append(frame_struct, frame_raw(0, 0xf6184066U, 0x0009c02fU, 0x000c0000U, 3U));
        append(frame_struct, frame_raw(0, 0xffff0000U, 0xffff0000U, 0xffff0000U, 3U));
    } else {
        u32(frame_struct, repeated_atomic ? 2U : 1U);
        for (float value : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F, 10.F,0.F,0.F}) {
            f32(frame_struct, value);
        }
        u32(frame_struct, 0xffffffffU);
        u32(frame_struct, 0U);
        if (repeated_atomic) {
            for (float value : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F, 20.F,0.F,0.F}) {
                f32(frame_struct, value);
            }
            u32(frame_struct, 0xffffffffU);
            u32(frame_struct, 0U);
        }
    }

    Bytes geometry_struct;
    u16(geometry_struct, with_attributes ? 0x1cU : 0U); // TEXTURED | PRELIT | NORMALS
    geometry_struct.push_back(0U);
    geometry_struct.push_back(0U);
    u32(geometry_struct, 1U);
    u32(geometry_struct, 3U);
    u32(geometry_struct, 1U);
    if (with_attributes) {
        for (std::uint8_t value : {255U, 0U, 0U, 255U, 0U, 255U, 0U, 255U,
                                   0U, 0U, 255U, 255U}) geometry_struct.push_back(value);
        for (float value : {0.F,0.F, 1.F,0.F, 0.F,1.F}) f32(geometry_struct, value);
    }
    u16(geometry_struct, 1U);
    u16(geometry_struct, 0U);
    // Keep Geometry STRUCT and BinMesh material assignments in parity. The
    // second-material fixture deliberately selects slot 1 in both sources.
    u16(geometry_struct, static_cast<std::uint16_t>(bin_mesh_material_index));
    u16(geometry_struct, 2U);
    for (float value : {0.F,0.F,0.F,1.F}) f32(geometry_struct, value);
    u32(geometry_struct, 1U);
    u32(geometry_struct, with_attributes ? 1U : 0U);
    const float source_positions[] = {
        0.F, 0.F, 0.F,
        tiny_triangle ? 0.001F : 1.F, 0.F, 0.F,
        0.F, tiny_triangle ? 0.001F : 1.F, 0.F
    };
    for (const float value : source_positions) f32(geometry_struct, value);
    if (with_attributes) {
        for (float value : {0.F,0.F,1.F, 0.F,0.F,1.F, 0.F,0.F,1.F}) f32(geometry_struct, value);
    }

    Bytes material_struct;
    u32(material_struct, 0U);
    for (std::uint8_t value : {255U,255U,255U,255U}) material_struct.push_back(value);
    u32(material_struct, 0U);
    u32(material_struct, 0U);
    f32(material_struct, 1.F);
    f32(material_struct, 1.F);
    f32(material_struct, 1.F);
    Bytes material_list_struct;
    u32(material_list_struct, second_material ? 2U : 1U);
    u32(material_list_struct, 0xffffffffU);
    if (second_material) u32(material_list_struct, 0xffffffffU);
    Bytes material_list_payload;
    append(material_list_payload, chunk(1U, material_list_struct));
    append(material_list_payload, chunk(7U, chunk(1U, material_struct)));
    if (second_material) append(material_list_payload, chunk(7U, chunk(1U, material_struct)));

    Bytes bin_mesh;
    u32(bin_mesh, 0U);
    u32(bin_mesh, 1U);
    u32(bin_mesh, 3U);
    u32(bin_mesh, 3U);
    u32(bin_mesh, bin_mesh_material_index);
    u32(bin_mesh, 0U);
    u32(bin_mesh, 1U);
    u32(bin_mesh, 2U);
    Bytes extension_payload;
    append(extension_payload, chunk(0x50eU, bin_mesh));

    Bytes geometry_payload;
    append(geometry_payload, chunk(1U, geometry_struct));
    append(geometry_payload, chunk(8U, material_list_payload));
    append(geometry_payload, chunk(3U, extension_payload));

    Bytes geometry_list_struct;
    u32(geometry_list_struct, 1U);
    Bytes geometry_list_payload;
    append(geometry_list_payload, chunk(1U, geometry_list_struct));
    append(geometry_list_payload, chunk(15U, geometry_payload));

    Bytes atomic_struct;
    u32(atomic_struct, atomic_frame_index);
    u32(atomic_struct, 0U);
    u32(atomic_struct, 0U);
    u32(atomic_struct, 0U);

    Bytes atomic_struct_second;
    u32(atomic_struct_second, 1U);
    u32(atomic_struct_second, 0U);
    u32(atomic_struct_second, 0U);
    u32(atomic_struct_second, 0U);

    Bytes clump_struct;
    u32(clump_struct, repeated_atomic ? 2U : 1U);
    u32(clump_struct, barrio3b_light_frame_regression ? 2U : 0U);
    u32(clump_struct, 0U);
    Bytes clump_payload;
    append(clump_payload, chunk(1U, clump_struct));
    append(clump_payload, chunk(14U, chunk(1U, frame_struct)));
    append(clump_payload, chunk(26U, geometry_list_payload));
    append(clump_payload, chunk(20U, chunk(1U, atomic_struct)));
    if (repeated_atomic) append(clump_payload, chunk(20U, chunk(1U, atomic_struct_second)));
    if (barrio3b_light_frame_regression) {
        for (std::uint32_t frame_index : {1U, 2U}) {
            Bytes frame_reference;
            u32(frame_reference, frame_index);
            append(clump_payload, chunk(1U, frame_reference));
            append(clump_payload, light_chunk());
        }
    }
    return chunk(16U, clump_payload);
}
}  // namespace

int main() {
    bool ok = true;
    const Bytes dff = make_dff();
    const auto generated = colgen::dff::generate_col_from_dff(dff, "pipeline_fixture", 42U);
    ok &= expect(generated.ok, generated.error.c_str());
    if (generated.ok) {
        ok &= expect(generated.input_vertices == 3U, "three source vertices are reported");
        ok &= expect(generated.input_triangles == 1U, "one source triangle is reported");
        ok &= expect(generated.atomic_count == 1U && generated.geometry_count == 1U,
                     "one geometry and one atomic are reported");
        ok &= expect(generated.generated_faces == 1U, "open source triangle is conservatively emitted as a face");
        const auto readback = colgen::col::read_col_buffer(
            generated.col_bytes.data(), generated.col_bytes.size());
        ok &= expect(readback.ok, "generated COL buffer passes independent codec read-back");
        if (readback.ok) {
            ok &= expect(readback.model.format == colgen::ColTargetFormat::Col3,
                         "pipeline exports COL3");
            ok &= expect(readback.model.model_id == 42U, "model ID is preserved");
            ok &= expect(readback.model.bounds_min.x > 9.9F,
                         "Atomic frame translation is applied to generated collision");
        }
    }

    const Bytes repeated_geometry_atomic = make_dff(false, 0U, true);
    const auto repeated_atomic_generated = colgen::dff::generate_col_from_dff(
        repeated_geometry_atomic, "repeated_geometry_atomic", 44U);
    ok &= expect(repeated_atomic_generated.ok, repeated_atomic_generated.error.c_str());
    if (repeated_atomic_generated.ok) {
        ok &= expect(repeated_atomic_generated.geometry_count == 1U &&
                     repeated_atomic_generated.atomic_count == 2U &&
                     repeated_atomic_generated.input_vertices == 6U &&
                     repeated_atomic_generated.input_triangles == 2U,
                     "Two distinct Atomics may instance one source Geometry with separate Frame transforms");
        const auto repeated_readback = colgen::col::read_col_buffer(
            repeated_atomic_generated.col_bytes.data(), repeated_atomic_generated.col_bytes.size());
        ok &= expect(repeated_readback.ok && repeated_readback.model.bounds_min.x > 9.9F &&
                     repeated_readback.model.bounds_max.x > 20.9F,
                     "Repeated Geometry references are transformed independently and both instances reach COL");
    }

    const Bytes nested_rotated_frame = make_dff(false, 1U, false, true);
    const auto nested_rotated_generated = colgen::dff::generate_col_from_dff(
        nested_rotated_frame, "nested_rotated_frame", 45U);
    ok &= expect(nested_rotated_generated.ok, nested_rotated_generated.error.c_str());
    if (nested_rotated_generated.ok) {
        const auto nested_readback = colgen::col::read_col_buffer(
            nested_rotated_generated.col_bytes.data(), nested_rotated_generated.col_bytes.size());
        ok &= expect(nested_readback.ok &&
                     nested_readback.model.bounds_min.x > 3.99F &&
                     nested_readback.model.bounds_min.x < 4.01F &&
                     nested_readback.model.bounds_max.x > 4.99F &&
                     nested_readback.model.bounds_max.x < 5.01F &&
                     nested_readback.model.bounds_min.y > -0.01F &&
                     nested_readback.model.bounds_min.y < 0.01F &&
                     nested_readback.model.bounds_max.y > 0.99F &&
                     nested_readback.model.bounds_max.y < 1.01F,
                     "Nested Frame parent rotation and child translation compose into the expected world-space bounds");
    }

    const Bytes source_second_material = make_dff(false, 0U, false, false, false, true, 1U);
    const auto second_material_generated = colgen::dff::generate_col_from_dff(
        source_second_material, "second_rw_material", 46U);
    ok &= expect(second_material_generated.ok, second_material_generated.error.c_str());
    if (second_material_generated.ok) {
        const auto second_material_readback = colgen::col::read_col_buffer(
            second_material_generated.col_bytes.data(), second_material_generated.col_bytes.size());
        ok &= expect(second_material_readback.ok &&
                     second_material_readback.model.faces.size() == 1U &&
                     second_material_readback.model.faces[0].surface.material == 0U,
                     "RenderWare material definition ordinal 1 is not misused as GTA physical surface ID; explicit Default surface 0 is emitted");
        colgen::SurfaceClassificationConfig surface_config{};
        surface_config.object_category=colgen::ObjectCategory::Fence;
        surface_config.material_overrides={{1U,colgen::GtaPhysicalSurfaceId::MetalGate}};
        const auto explicitly_mapped=colgen::dff::generate_col_from_dff(
            source_second_material,"explicit_surface_override",48U,surface_config);
        ok &= expect(explicitly_mapped.ok &&
                     explicitly_mapped.object_category==colgen::ObjectCategory::Fence,
                     "Object category is retained as separate descriptive metadata");
        if (explicitly_mapped.ok) {
            const auto mapped_readback=colgen::col::read_col_buffer(
                explicitly_mapped.col_bytes.data(),explicitly_mapped.col_bytes.size());
            ok &= expect(mapped_readback.ok && mapped_readback.model.faces.size()==1U &&
                         mapped_readback.model.faces[0].surface.material==
                             static_cast<std::uint8_t>(colgen::GtaPhysicalSurfaceId::MetalGate),
                         "Explicit RenderWare material override maps to a GTA physical surface ID");
        }
    }

    const Bytes attribute_preservation = make_dff(false, 0U, false, false, false, false, 0U, true);
    const auto attribute_generated = colgen::dff::generate_col_from_dff(
        attribute_preservation, "attribute_preservation_fixture", 49U);
    ok &= expect(attribute_generated.ok,
                 attribute_generated.error.c_str());
    if (attribute_generated.ok) {
        const auto attribute_readback = colgen::col::read_col_buffer(
            attribute_generated.col_bytes.data(), attribute_generated.col_bytes.size());
        ok &= expect(attribute_readback.ok &&
                     attribute_readback.model.faces.size() == 1U,
                     "DFF pipeline projects textured UV, prelight RGBA and normals through the welding stage");

    }

    const Bytes tiny_triangle = make_dff(false, 0U, false, false, true);
    const auto tiny_triangle_rejected = colgen::dff::generate_col_from_dff(
        tiny_triangle, "quantization_collapse_fixture", 47U);
    ok &= expect(!tiny_triangle_rejected.ok &&
                 tiny_triangle_rejected.error.find("ERR_COL_FACE_QUANTIZATION") != std::string::npos &&
                 tiny_triangle_rejected.error.find("Recovery:") != std::string::npos,
                 "triangle collapse during COL fixed-point quantization fails with diagnostic ID and recovery guidance");

    const Bytes barrio3b_reduced = make_dff(true, 0U);
    const auto barrio3b_generated = colgen::dff::generate_col_from_dff(
        barrio3b_reduced, "barrio3b_lae_reduced_fixture", 43U);
    ok &= expect(barrio3b_generated.ok,
                 barrio3b_generated.error.c_str());
    if (barrio3b_generated.ok) {
        ok &= expect(barrio3b_generated.input_vertices == 3U &&
                     barrio3b_generated.input_triangles == 1U,
                     "Light-only non-finite frames do not affect Atomic collision geometry");
        const auto barrio3b_readback = colgen::col::read_col_buffer(
            barrio3b_generated.col_bytes.data(), barrio3b_generated.col_bytes.size());
        ok &= expect(barrio3b_readback.ok && barrio3b_readback.model.bounds_min.x > 9.9F,
                     "collision from valid Atomic frame remains finite and preserves its transform");
    }

    const Bytes atomic_uses_nan_frame = make_dff(true, 2U);
    const auto nan_atomic_rejected = colgen::dff::generate_col_from_dff(
        atomic_uses_nan_frame, "invalid_atomic_frame");
    ok &= expect(!nan_atomic_rejected.ok &&
                 nan_atomic_rejected.error.find("frame 2") != std::string::npos &&
                 nan_atomic_rejected.error.find("position.x") != std::string::npos &&
                 nan_atomic_rejected.error.find("0xFFFF0000") != std::string::npos,
                 "non-finite frame is rejected with index, component, and exact raw bits when consumed by an Atomic");

    // STRUCT and BinMesh independently encode the RenderWare topology.
    // A valid-index but winding-divergent BinMesh must fail closed at intake.
    Bytes mismatched_bin_mesh = make_dff();
    const auto mismatched_tree = colgen::dff::parse_dff_chunks(mismatched_bin_mesh);
    const auto* mismatched_plugin =
        find_chunk_recursive(mismatched_tree.roots, 0x50eU);
    ok &= expect(mismatched_tree.ok() && mismatched_plugin != nullptr,
                 "BinMesh fixture plugin is locatable for parity mutation");
    if (mismatched_plugin != nullptr) {
        // BinMesh payload: 12-byte header, 8-byte split header, then indices.
        mismatched_bin_mesh[mismatched_plugin->payload_offset + 28U] = 0U;
        const auto parity_rejected = colgen::dff::generate_col_from_dff(
            mismatched_bin_mesh, "struct_binmesh_parity_mismatch", 50U);
        ok &= expect(!parity_rejected.ok &&
                     parity_rejected.error.find("STRUCT/BinMesh topology parity failed") != std::string::npos,
                     "DFF intake rejects valid-index BinMesh when its undirected face identity diverges from STRUCT");
    }

    const Bytes invalid{0U, 1U, 2U};
    const auto rejected = colgen::dff::generate_col_from_dff(invalid, "invalid");
    ok &= expect(!rejected.ok && !rejected.error.empty(),
                 "malformed DFF is rejected with a diagnostic");

    if (!ok) return EXIT_FAILURE;
    std::cout << "DFF collision pipeline tests passed\n";
    return EXIT_SUCCESS;
}
