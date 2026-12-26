#include "colgen/dff/dff_geometry_intake.hpp"
#include "colgen/geometry_lifecycle.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
void u16(Bytes& o, std::uint16_t v) { o.push_back(static_cast<std::uint8_t>(v)); o.push_back(static_cast<std::uint8_t>(v >> 8U)); }
void u32(Bytes& o, std::uint32_t v) { for (unsigned i=0;i<4U;++i) o.push_back(static_cast<std::uint8_t>(v >> (i*8U))); }
void f32(Bytes& o, float v) { u32(o, std::bit_cast<std::uint32_t>(v)); }
Bytes chunk(std::uint32_t type, const Bytes& p) { Bytes o; u32(o,type); u32(o,static_cast<std::uint32_t>(p.size())); u32(o,0x1803ffffU); o.insert(o.end(),p.begin(),p.end()); return o; }
void append(Bytes& o,const Bytes& v) { o.insert(o.end(),v.begin(),v.end()); }
Bytes make_fixture(bool include_normals = true, bool nonfinite_frame = false,
                   std::uint32_t textured_marker = 1U) {
    Bytes fs; u32(fs,1U);
    std::array<float,12> frame_values{1.F,0.F,0.F,0.F,1.F,0.F,0.F,0.F,1.F,4.F,5.F,6.F};
    if(nonfinite_frame) frame_values[0]=std::numeric_limits<float>::quiet_NaN();
    for(float v:frame_values) f32(fs,v);
    u32(fs,0xffffffffU); u32(fs,0x55U);
    Bytes gs; u16(gs,include_normals ? 0x1cU : 0x0cU); gs.push_back(1U); gs.push_back(0U); u32(gs,1U); u32(gs,3U); u32(gs,1U);
    for(std::uint8_t v:{255U,128U,64U,255U, 10U,20U,30U,255U, 1U,2U,3U,255U}) gs.push_back(v);
    for(float v:{0.F,0.F,1.F,0.F,0.F,1.F}) f32(gs,v);
    u16(gs,2U); u16(gs,0U); u16(gs,0U); u16(gs,1U);
    for(float v:{0.F,0.F,0.F,1.F}) f32(gs,v);
    u32(gs,1U); u32(gs,include_normals ? 1U : 0U);
    for(float v:{0.F,0.F,0.F,1.F,0.F,0.F,0.F,1.F,0.F}) f32(gs,v);
    if(include_normals) {
        for(float v:{0.F,0.F,1.F,0.F,0.F,1.F,0.F,0.F,1.F}) f32(gs,v);
    }
    Bytes ms; u32(ms,0U); for(unsigned i=0;i<4U;++i) ms.push_back(255U);
    u32(ms,0x77U); u32(ms,textured_marker); f32(ms,1.F); f32(ms,1.F); f32(ms,1.F);

    const auto make_rw_string = [](const std::string& value) {
        Bytes payload(value.begin(), value.end());
        payload.push_back(0U);
        while (payload.size() % 4U != 0U) payload.push_back(0U);
        return payload;
    };
    Bytes texture_struct; u32(texture_struct,0x00000102U);
    Bytes texture_payload;
    append(texture_payload,chunk(1U,texture_struct));
    append(texture_payload,chunk(2U,make_rw_string("concrete_wall")));
    append(texture_payload,chunk(2U,make_rw_string("concrete_wall_mask")));
    append(texture_payload,chunk(3U,{}));
    Bytes material_payload;
    append(material_payload,chunk(1U,ms));
    append(material_payload,chunk(6U,texture_payload));

    Bytes mls; u32(mls,2U); u32(mls,0xffffffffU); u32(mls,0U);
    Bytes mlp; append(mlp,chunk(1U,mls)); append(mlp,chunk(7U,material_payload));
    Bytes bm; u32(bm,0U); u32(bm,1U); u32(bm,3U); u32(bm,3U); u32(bm,1U); u32(bm,0U); u32(bm,1U); u32(bm,2U);
    Bytes ext; append(ext,chunk(0x50eU,bm));
    const Bytes breakable_payload{0x10U,0x20U,0x30U,0x40U};
    const Bytes extra_color_payload{0x01U,0x02U,0x03U,0x04U,0x05U};
    const Bytes effects_payload{0xa1U,0xb2U,0xc3U};
    append(ext,chunk(39056125U,breakable_payload));
    append(ext,chunk(39056121U,extra_color_payload));
    append(ext,chunk(39056120U,effects_payload));
    Bytes gp; append(gp,chunk(1U,gs)); append(gp,chunk(8U,mlp)); append(gp,chunk(3U,ext));
    Bytes gls; u32(gls,2U); Bytes glp; append(glp,chunk(1U,gls)); append(glp,chunk(15U,gp)); append(glp,chunk(15U,gp));
    Bytes as; u32(as,0U); u32(as,0U); u32(as,0x11U); u32(as,0x101U);
    Bytes as2; u32(as2,0U); u32(as2,1U); u32(as2,0x22U); u32(as2,0x202U);
    Bytes as3; u32(as3,0U); u32(as3,0U); u32(as3,0x33U); u32(as3,0x303U);
    Bytes cs; u32(cs,3U); u32(cs,0U); u32(cs,0U);
    Bytes cp; append(cp,chunk(1U,cs)); append(cp,chunk(14U,chunk(1U,fs))); append(cp,chunk(26U,glp));
    append(cp,chunk(20U,chunk(1U,as))); append(cp,chunk(20U,chunk(1U,as2))); append(cp,chunk(20U,chunk(1U,as3)));
    return chunk(16U,cp);
}
bool expect(bool v,const char* m) { if(!v) std::cerr<<"FAIL: "<<m<<"\n"; return v; }
}
int main() {
    const Bytes bytes=make_fixture();
    const auto result=colgen::dff::intake_dff_geometry(bytes,"intake_fixture.dff");
    const auto parsed=colgen::dff::parse_dff_chunks(bytes);
    const colgen::dff::Chunk* clump=nullptr;
    if(parsed.ok()) {
        for(const auto& root:parsed.roots) if(root.type==16U) clump=&root;
    }
    const auto decoded=(clump!=nullptr)
        ? colgen::dff::decode_dff_document(*clump,bytes)
        : colgen::dff::DocumentResult{};
    bool ok=true;
    ok &= expect(parsed.ok() && clump!=nullptr && decoded.ok(),
        "Independent parser/document decode is available for exact intake parity checks");
    ok &= expect(result.ok && result.source!=nullptr,"DFF parser creates an immutable M1 source");
    if(result.ok && result.source) {
        const auto& source=*result.source;
        const auto& g=source.geometry();

        const std::array<std::uint32_t,4> expected_plugin_ids{
            0x50eU,39056125U,39056121U,39056120U
        };
        const std::array<std::string,4> expected_plugin_digests{
            "3b57d7450ea67e88bab81b51602d581a0f8c52ae6e5dbcd351a55cc3734500b0",
            "f4e3f0b04771c047e227c9ecaba65d3fe2fd0e1eee0a7552b956d1a7c535a7cf",
            "74f81fe167d99b4cb41d6d0ccda82278caee9f3e2f25d5e5a3936ff3dcec60d0",
            "d09bd87927ea5983584577dcf884462e5b4ea055bdd1d5224efccf9e77612bb9"
        };
        bool plugin_inventory_ok = g.source_plugins.size() == 8U &&
            g.geometries.size() == 2U &&
            g.geometries[0].first_source_plugin == 0U &&
            g.geometries[0].source_plugin_count == 4U &&
            g.geometries[1].first_source_plugin == 4U &&
            g.geometries[1].source_plugin_count == 4U;
        for (std::size_t geometry_index = 0; plugin_inventory_ok && geometry_index < 2U; ++geometry_index) {
            for (std::size_t plugin_index = 0; plugin_index < expected_plugin_ids.size(); ++plugin_index) {
                const auto& plugin = g.source_plugins[geometry_index * 4U + plugin_index];
                plugin_inventory_ok = plugin_inventory_ok &&
                    plugin.geometry_index == geometry_index &&
                    plugin.plugin_id == expected_plugin_ids[plugin_index] &&
                    plugin.decode_state == (plugin_index == 0U
                        ? colgen::SourcePluginDecodeState::Decoded
                        : colgen::SourcePluginDecodeState::Opaque) &&
                    plugin.payload_sha256 == expected_plugin_digests[plugin_index];
            }
        }
        ok &= expect(plugin_inventory_ok,
            "Geometry plugin inventory preserves BinMesh and opaque plugin IDs, ranges, decode states, and payload digests");

        bool geometry_offsets_match = parsed.ok() && clump != nullptr;
        const colgen::dff::Chunk* source_geometry_list = nullptr;
        if (geometry_offsets_match) {
            for (const auto& child : clump->children) {
                if (child.type == 26U) {
                    if (source_geometry_list != nullptr) geometry_offsets_match = false;
                    source_geometry_list = &child;
                }
            }
            geometry_offsets_match = geometry_offsets_match && source_geometry_list != nullptr;
        }
        std::vector<const colgen::dff::Chunk*> source_geometry_chunks;
        if (geometry_offsets_match) {
            for (const auto& child : source_geometry_list->children) {
                if (child.type == 15U) source_geometry_chunks.push_back(&child);
            }
            geometry_offsets_match = source_geometry_chunks.size() == g.geometries.size();
        }
        for (std::size_t i = 0; geometry_offsets_match && i < source_geometry_chunks.size(); ++i) {
            geometry_offsets_match =
                g.geometries[i].source_chunk_offset == source_geometry_chunks[i]->header_offset;
        }
        ok &= expect(geometry_offsets_match,
            "Every canonical Geometry source offset matches its original DFF chunk header offset");
        ok &= expect(source.descriptor().source_content_sha256==colgen::geometry::compute_sha256_hex(bytes.data(),bytes.size()),"source SHA-256 is computed from exact input bytes");
        ok &= expect(source.descriptor().source_byte_size==bytes.size(),"source byte size is exact");
        ok &= expect(g.geometries.size()==2U && g.geometries[0].geometry_index==0U &&
            g.geometries[1].geometry_index==1U,"Every Geometry index and identity is retained");
        ok &= expect(g.geometries[0].vertex_count==3U && g.geometries[0].triangle_count==1U &&
            g.geometries[1].first_vertex==3U && g.geometries[1].first_triangle==1U,
            "Per-Geometry vertex and triangle source ranges are retained");
        ok &= expect(g.atomics.size()==3U && g.atomics[0].atomic_index==0U &&
            g.atomics[0].geometry_index==0U && g.atomics[0].frame_id==0 &&
            g.atomics[0].source_flags==0x11U && g.atomics[0].source_reserved==0x101U &&
            g.atomics[1].atomic_index==1U && g.atomics[1].geometry_index==1U &&
            g.atomics[1].source_flags==0x22U && g.atomics[1].source_reserved==0x202U &&
            g.atomics[2].atomic_index==2U && g.atomics[2].geometry_index==0U &&
            g.atomics[2].source_flags==0x33U && g.atomics[2].source_reserved==0x303U,
            "Every Atomic identity, flags, and repeated Geometry reference are retained");
        ok &= expect(g.vertices.size()==6U && g.vertices[1].x==1.0 && g.vertices[2].y==1.0 &&
            g.vertices[4].x==1.0 && g.vertices[5].y==1.0,
            "Source positions exactly match both decoded Geometry arrays");
        ok &= expect(g.triangles.size()==2U && g.triangles[0].i0==0U &&
            g.triangles[0].i1==1U && g.triangles[0].i2==2U &&
            g.triangles[1].i0==3U && g.triangles[1].i1==4U && g.triangles[1].i2==5U,
            "BinMesh triangle indices exactly match both decoded Geometry arrays");
        const auto& decoded0=decoded.document.geometries[0].data;
        const auto& decoded1=decoded.document.geometries[1].data;
        bool positions_match = decoded0.morph_targets[0].positions_xyz.size() == 9U &&
            decoded1.morph_targets[0].positions_xyz.size() == 9U;
        for (std::size_t i = 0; positions_match && i < 9U; i += 3U) {
            positions_match = g.vertices[i / 3U].x == decoded0.morph_targets[0].positions_xyz[i] &&
                g.vertices[i / 3U].y == decoded0.morph_targets[0].positions_xyz[i + 1U] &&
                g.vertices[i / 3U].z == decoded0.morph_targets[0].positions_xyz[i + 2U] &&
                g.vertices[3U + i / 3U].x == decoded1.morph_targets[0].positions_xyz[i] &&
                g.vertices[3U + i / 3U].y == decoded1.morph_targets[0].positions_xyz[i + 1U] &&
                g.vertices[3U + i / 3U].z == decoded1.morph_targets[0].positions_xyz[i + 2U];
        }
        ok &= expect(positions_match,
            "Every SourceGeometry position component exactly matches parser float32 values");
        ok &= expect(g.triangle_material_indices.size() == 2U &&
            g.triangle_material_indices[0] == 0U && g.triangle_material_indices[1] == 1U &&
            g.triangle_material_slots.size() == 2U &&
            g.triangle_material_slots[0] == 1U && g.triangle_material_slots[1] == 1U &&
            g.triangle_material_local_definitions.size() == 2U &&
            g.triangle_material_local_definitions[0] == 0U &&
            g.triangle_material_local_definitions[1] == 0U,
            "Global source identities, local material ordinals, and original MaterialList slots remain distinct");
        ok &= expect(g.source_struct_triangles.size() == 2U &&
            g.source_bin_mesh_triangles.size() == 2U &&
            g.source_struct_triangles[0].vertex0 == 0U &&
            g.source_struct_triangles[0].vertex1 == 2U &&
            g.source_struct_triangles[0].vertex2 == 1U &&
            g.source_struct_triangles[1].geometry_index == 1U &&
            g.source_bin_mesh_triangles[0].vertex0 == 0U &&
            g.source_bin_mesh_triangles[0].vertex1 == 1U &&
            g.source_bin_mesh_triangles[0].vertex2 == 2U &&
            g.source_struct_triangles[0].material_slot == 0U &&
            g.source_bin_mesh_triangles[0].material_slot == 1U &&
            g.triangles[0].i0 == 0U && g.triangles[0].i1 == 1U && g.triangles[0].i2 == 2U,
            "Both raw topologies are preserved while BinMesh is selected for collision projection");
        ok &= expect(g.bin_mesh_splits.size() == 2U && g.bin_mesh_indices.size() == 6U &&
            g.bin_mesh_splits[0].first_index == 0U && g.bin_mesh_splits[0].index_count == 3U &&
            g.bin_mesh_indices[0] == 0U && g.bin_mesh_indices[1] == 1U &&
            g.bin_mesh_indices[2] == 2U,
            "Original BinMesh split boundaries and index payloads are retained");
        ok &= expect(g.materials.size() == 2U &&
            g.materials[0].renderware_flags == decoded.document.geometries[0].material_definitions[0].flags &&
            g.materials[0].source_reserved == 0x77U &&
            g.materials[0].texture_name == "concrete_wall" &&
            g.materials[0].texture_mask_name == "concrete_wall_mask" &&
            g.materials[0].texture_filter_addressing == 0x00000102U &&
            decoded.document.geometries[0].material_definitions[0].texture_name == "concrete_wall" &&
            decoded.document.geometries[0].material_definitions[0].texture_mask_name == "concrete_wall_mask" &&
            decoded.document.geometries[0].material_definitions[0].texture_filter_addressing == 0x00000102U &&
            g.materials[0].color_rgba == decoded.document.geometries[0].material_definitions[0].color_rgba &&
            g.materials[0].ambient == decoded.document.geometries[0].material_definitions[0].ambient &&
            g.geometries[0].material_slot_count == 2U &&
            g.geometries[0].morph_target_count == 1U &&
            g.geometries[0].has_positions && g.geometries[0].has_bin_mesh &&
            g.geometries[0].bin_mesh_indices_present &&
            g.material_slot_to_definition[0] == 0U && g.material_slot_to_definition[1] == 0U &&
            g.geometries[1].first_material == 1U && g.material_slot_to_definition[3] == 1U,
            "Decoded material properties and per-Geometry slot-to-definition mapping are retained");
        ok &= expect(g.normals.size() == 6U && g.normals[0].z == 1.0 &&
            g.normals[5].z == 1.0, "Decoded morph-target normals are retained");
        ok &= expect(g.uv_sets.size() == 2U && g.uv_sets[0].size() == 6U &&
            g.uv_sets[1].size() == 6U && g.uv_sets[0][2] == 1.0F &&
            g.geometries[1].first_uv_set == 1U,
            "UV sets and their per-Geometry ranges are retained");
        ok &= expect(g.vertex_colors_rgba.size() == 24U &&
            g.vertex_colors_rgba[0] == 255U && g.vertex_colors_rgba[5] == 20U &&
            g.geometries[1].first_color_byte == 12U &&
            g.geometries[1].color_byte_count == 12U,
            "Prelight colors and their per-Geometry byte ranges are retained");
        ok &= expect(g.frames.size()==1U && g.frames[0].local_transform.m[12]==4.0 &&
            g.frames[0].local_transform.m[13]==5.0 && g.frames[0].local_transform.m[14]==6.0 &&
            g.frames[0].source_flags==0x55U &&
            g.frames[0].source_transform_bits[9] == std::bit_cast<std::uint32_t>(4.0F) &&
            g.frames[0].source_transform_finite,
            "Frame local transform, exact float bits, and flags are retained without applying them to source vertices");

        bool all_frame_bits_match = decoded.ok() && decoded.document.frames.size() == g.frames.size();
        if (all_frame_bits_match) {
            const auto& frame = decoded.document.frames[0];
            const std::array<float, 12> raw_values{
                frame.right[0], frame.right[1], frame.right[2],
                frame.up[0], frame.up[1], frame.up[2],
                frame.at[0], frame.at[1], frame.at[2],
                frame.position[0], frame.position[1], frame.position[2]
            };
            for (std::size_t i = 0; i < raw_values.size(); ++i) {
                all_frame_bits_match = all_frame_bits_match &&
                    g.frames[0].source_transform_bits[i] == std::bit_cast<std::uint32_t>(raw_values[i]);
            }
        }
        ok &= expect(all_frame_bits_match,
            "All twelve source Frame float32 components preserve their exact bit patterns");
        ok &= expect(g.frames.size()==1U && g.atomics.size()==3U &&
            result.geometry_count==2U && result.atomic_count==3U,
            "M1 SourceGeometry is the sole immutable owner of Frame and Atomic scene identity");
        bool uv_match = decoded0.uv_sets.size()==g.geometries[0].uv_set_count &&
            decoded1.uv_sets.size()==g.geometries[1].uv_set_count;
        for(std::size_t set=0;uv_match && set<decoded0.uv_sets.size();++set)
            uv_match = decoded0.uv_sets[set] == g.uv_sets[g.geometries[0].first_uv_set+set];
        for(std::size_t set=0;uv_match && set<decoded1.uv_sets.size();++set)
            uv_match = decoded1.uv_sets[set] == g.uv_sets[g.geometries[1].first_uv_set+set];
        ok &= expect(uv_match,"Every UV coordinate in every UV set exactly matches decoder output");
        bool colors_match = true;
        for(std::size_t i=0;i<decoded0.vertex_colors_rgba.size();++i)
            colors_match = colors_match && decoded0.vertex_colors_rgba[i]==g.vertex_colors_rgba[i];
        for(std::size_t i=0;i<decoded1.vertex_colors_rgba.size();++i)
            colors_match = colors_match && decoded1.vertex_colors_rgba[i]==g.vertex_colors_rgba[12U+i];
        ok &= expect(colors_match,"Every prelight color byte exactly matches decoder output");
        bool normals_match = true;
        for(std::size_t i=0;i<decoded0.morph_targets[0].normals_xyz.size();++i) {
            const std::size_t vertex=i/3U, axis=i%3U;
            const auto& n=g.normals[vertex];
            const double value=axis==0U?n.x:(axis==1U?n.y:n.z);
            normals_match = normals_match && value==decoded0.morph_targets[0].normals_xyz[i];
        }
        for(std::size_t i=0;i<decoded1.morph_targets[0].normals_xyz.size();++i) {
            const std::size_t vertex=3U+i/3U, axis=i%3U;
            const auto& n=g.normals[vertex];
            const double value=axis==0U?n.x:(axis==1U?n.y:n.z);
            normals_match = normals_match && value==decoded1.morph_targets[0].normals_xyz[i];
        }
        ok &= expect(normals_match,"Every morph-target normal component exactly matches decoder output");
    }
    const auto marker_without_texture = colgen::dff::intake_dff_geometry(
        make_fixture(true, false, 0U), "marker_without_texture.dff");
    ok &= expect(!marker_without_texture.ok,
        "Material STRUCT textured marker 0 cannot coexist with a TEXTURE child");

    const auto invalid_texture_marker = colgen::dff::intake_dff_geometry(
        make_fixture(true, false, 2U), "invalid_texture_marker.dff");
    ok &= expect(!invalid_texture_marker.ok,
        "Material STRUCT textured marker must be boolean");

    const auto no_normal_bytes=make_fixture(false);
    const auto no_normals=colgen::dff::intake_dff_geometry(no_normal_bytes,"no_normals.dff");
    ok &= expect(no_normals.ok && no_normals.source!=nullptr,
        "Geometry without morph-target normals remains a valid source intake");
    if(no_normals.ok && no_normals.source) {
        const auto& ng=no_normals.source->geometry();
        bool zero_normals=ng.normals.size()==ng.vertices.size();
        for(const auto& normal:ng.normals)
            zero_normals = zero_normals && normal.x==0.0 && normal.y==0.0 && normal.z==0.0;
        ok &= expect(!ng.geometries.empty() && !ng.geometries[0].has_normals && zero_normals,
            "Absent normals are represented by explicit per-Geometry absence metadata and aligned zero placeholders");
    }
    const auto nonfinite_frame_bytes=make_fixture(true,true);
    const auto nonfinite_frame=colgen::dff::intake_dff_geometry(
        nonfinite_frame_bytes,"nonfinite_frame.dff");
    ok &= expect(nonfinite_frame.ok && nonfinite_frame.source!=nullptr,
        "Intake preserves non-finite Frame source data for later Atomic-use validation");
    if(nonfinite_frame.ok && nonfinite_frame.source) {
        const auto& frame=nonfinite_frame.source->geometry().frames[0];
        ok &= expect(!frame.source_transform_finite && frame.first_non_finite_component==0U &&
            frame.source_transform_bits[0]==std::bit_cast<std::uint32_t>(
                std::numeric_limits<float>::quiet_NaN()) &&
            std::isnan(frame.local_transform.m[0]),
            "Non-finite Frame value, diagnostic component, and exact raw bits survive source intake");
    }
    const Bytes invalid{0U,1U,2U};
    const auto rejected=colgen::dff::intake_dff_geometry(invalid,"bad.dff");
    ok &= expect(!rejected.ok && !rejected.error.empty(),"malformed DFF fails closed");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
