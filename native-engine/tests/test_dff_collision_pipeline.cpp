#include "colgen/dff/dff_collision_pipeline.hpp"
#include "colgen/col_codec.hpp"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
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

Bytes make_dff() {
    Bytes frame_struct;
    u32(frame_struct, 1U);
    for (float value : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F, 10.F,0.F,0.F}) {
        f32(frame_struct, value);
    }
    u32(frame_struct, 0xffffffffU);
    u32(frame_struct, 0U);

    Bytes geometry_struct;
    u16(geometry_struct, 0U);
    geometry_struct.push_back(0U);
    geometry_struct.push_back(0U);
    u32(geometry_struct, 1U);
    u32(geometry_struct, 3U);
    u32(geometry_struct, 1U);
    u16(geometry_struct, 1U);
    u16(geometry_struct, 0U);
    u16(geometry_struct, 0U);
    u16(geometry_struct, 2U);
    for (float value : {0.F,0.F,0.F,1.F}) f32(geometry_struct, value);
    u32(geometry_struct, 1U);
    u32(geometry_struct, 0U);
    for (float value : {0.F,0.F,0.F, 1.F,0.F,0.F, 0.F,1.F,0.F}) {
        f32(geometry_struct, value);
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
    u32(material_list_struct, 1U);
    u32(material_list_struct, 0xffffffffU);
    Bytes material_list_payload;
    append(material_list_payload, chunk(1U, material_list_struct));
    append(material_list_payload, chunk(7U, chunk(1U, material_struct)));

    Bytes bin_mesh;
    u32(bin_mesh, 0U);
    u32(bin_mesh, 1U);
    u32(bin_mesh, 3U);
    u32(bin_mesh, 3U);
    u32(bin_mesh, 0U);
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
    u32(atomic_struct, 0U);
    u32(atomic_struct, 0U);
    u32(atomic_struct, 0U);
    u32(atomic_struct, 0U);

    Bytes clump_struct;
    u32(clump_struct, 1U);
    u32(clump_struct, 0U);
    u32(clump_struct, 0U);
    Bytes clump_payload;
    append(clump_payload, chunk(1U, clump_struct));
    append(clump_payload, chunk(14U, chunk(1U, frame_struct)));
    append(clump_payload, chunk(26U, geometry_list_payload));
    append(clump_payload, chunk(20U, chunk(1U, atomic_struct)));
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

    const Bytes invalid{0U, 1U, 2U};
    const auto rejected = colgen::dff::generate_col_from_dff(invalid, "invalid");
    ok &= expect(!rejected.ok && !rejected.error.empty(),
                 "malformed DFF is rejected with a diagnostic");

    if (!ok) return EXIT_FAILURE;
    std::cout << "DFF collision pipeline tests passed\n";
    return EXIT_SUCCESS;
}
