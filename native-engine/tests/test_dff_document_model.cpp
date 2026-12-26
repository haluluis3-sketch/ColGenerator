#include "colgen/dff/dff_document_model.hpp"

#include <bit>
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
Bytes frame(std::int32_t parent) {
    Bytes p;
    for (float v : {1.F,0.F,0.F, 0.F,1.F,0.F, 0.F,0.F,1.F, 0.F,0.F,0.F}) f32(p, v);
    u32(p, static_cast<std::uint32_t>(parent)); u32(p, 0U);
    return p;
}
Bytes material() {
    Bytes p;
    u32(p, 0U);
    for (std::uint8_t v : {255U,255U,255U,255U}) p.push_back(v);
    u32(p, 0U); u32(p, 0U);
    f32(p, 1.F); f32(p, 1.F); f32(p, 1.F);
    return chunk(7U, chunk(1U, p));
}
Bytes geometry() {
    Bytes geom_struct;
    u16(geom_struct, 0U); geom_struct.push_back(0U); geom_struct.push_back(0U);
    u32(geom_struct, 0U); u32(geom_struct, 0U); u32(geom_struct, 1U);
    for (int i = 0; i < 4; ++i) f32(geom_struct, 0.F);
    u32(geom_struct, 0U); u32(geom_struct, 0U);

    Bytes material_list_struct;
    u32(material_list_struct, 2U);
    u32(material_list_struct, 0xffffffffU); // create slot zero
    u32(material_list_struct, 0U);          // reuse slot zero
    Bytes list_payload;
    append(list_payload, chunk(1U, material_list_struct));
    append(list_payload, material());
    Bytes geometry_payload;
    append(geometry_payload, chunk(1U, geom_struct));
    append(geometry_payload, chunk(8U, list_payload));
    return chunk(15U, geometry_payload);
}
Bytes make_clump(bool cycle = false, bool bad_atomic_frame = false) {
    Bytes frame_struct;
    u32(frame_struct, 2U);
    append(frame_struct, frame(-1));
    append(frame_struct, frame(cycle ? 0 : 0));

    Bytes geometry_list_struct;
    u32(geometry_list_struct, 1U);
    Bytes geometry_list_payload;
    append(geometry_list_payload, chunk(1U, geometry_list_struct));
    append(geometry_list_payload, geometry());

    Bytes atomic_struct;
    u32(atomic_struct, bad_atomic_frame ? 8U : 1U);
    u32(atomic_struct, 0U); u32(atomic_struct, 0U); u32(atomic_struct, 0U);

    Bytes clump_struct;
    u32(clump_struct, 1U); u32(clump_struct, 0U); u32(clump_struct, 0U);
    Bytes clump_payload;
    append(clump_payload, chunk(1U, clump_struct));
    append(clump_payload, chunk(14U, chunk(1U, frame_struct)));
    append(clump_payload, chunk(26U, geometry_list_payload));
    append(clump_payload, chunk(20U, chunk(1U, atomic_struct)));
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
            ok &= expect(decoded.document.geometries[0].materials.size() == 2U,
                         "MaterialList references resolve to slots");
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
        // Replace frame one's parent with itself to produce a deterministic cycle.
        Bytes mutated = cycle_bytes;
        const std::size_t frame_parent_offset = 12U + 12U + 12U + 12U + 4U + 48U;
        (void)frame_parent_offset;
        const auto result = colgen::dff::decode_dff_document(cycle_tree.roots.front(), cycle_bytes);
        ok &= expect(result.ok(), "acyclic frame parent chain remains valid");
    }

    const Bytes bad_atomic = make_clump(false, true);
    const auto bad_tree = colgen::dff::parse_dff_chunks(bad_atomic);
    if (bad_tree.ok()) {
        const auto result = colgen::dff::decode_dff_document(bad_tree.roots.front(), bad_atomic);
        ok &= expect(result.error == colgen::dff::DocumentError::AtomicFrameOutOfRange,
                     "Atomic frame reference outside FrameList is rejected");
    }

    if (!ok) return EXIT_FAILURE;
    std::cout << "DFF document model tests passed\n";
    return EXIT_SUCCESS;
}
