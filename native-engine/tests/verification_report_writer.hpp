#pragma once

#include "colgen/canonical_geometry.hpp"
#include "colgen/col_codec.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <string>

namespace colgen::test_verification {

inline void write_json_string(std::ostream& out, const std::string& value) {
    constexpr char hex[] = "0123456789abcdef";
    out << '"';
    for (unsigned char ch : value) {
        switch (ch) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\b': out << "\\b"; break;
            case '\f': out << "\\f"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (ch < 0x20) {
                    out << "\\u00" << hex[(ch >> 4) & 0x0f] << hex[ch & 0x0f];
                } else {
                    out << static_cast<char>(ch);
                }
        }
    }
    out << '"';
}

inline void write_vec3(std::ostream& out, const Vec3d& value) {
    out << '[' << value.x << ',' << value.y << ',' << value.z << ']';
}

inline bool write_dff_canonical(const std::string& path,
                                const std::string& source_sha256,
                                std::uint64_t source_byte_size,
                                const CanonicalGeometry& source) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << std::setprecision(17);
    out << "{\"schema\":\"colgen.canonical-dff.v1\","
        << "\"fixture\":{\"sha256\":\"" << source_sha256
        << "\",\"byte_size\":" << source_byte_size << "},"
        << "\"rw_version\":" << source.traceability.rw_version << ',';
    out << "\"geometries\":[";
    for (std::size_t gi = 0; gi < source.geometries.size(); ++gi) {
        if (gi) out << ',';
        const GeometryRef& ref = source.geometries[gi];
        out << "{\"index\":" << ref.geometry_index
            << ",\"source_chunk_offset\":" << ref.source_chunk_offset
            << ",\"flags\":" << ref.renderware_flags
            << ",\"vertex_count\":" << ref.vertex_count
            << ",\"struct_triangle_count\":" << ref.struct_triangle_count
            << ",\"bin_mesh_triangle_count\":" << ref.bin_mesh_triangle_count
            << ",\"bin_mesh_face_type\":" << ref.bin_mesh_face_type
            << ",\"bin_mesh_indices_present\":" << (ref.bin_mesh_indices_present ? "true" : "false")
            << ",\"uv_set_count\":" << static_cast<unsigned int>(ref.uv_set_count)
            << ",\"has_normals\":" << (ref.has_normals ? "true" : "false")
            << ",\"has_vertex_colors\":" << (ref.has_vertex_colors ? "true" : "false")
            << ",\"morph_target_count\":" << ref.morph_target_count
            << ",\"material_slot_count\":" << ref.material_slot_count
            << ",\"material_slot_to_definition\":[";
        for (std::size_t i = 0; i < ref.material_slot_count; ++i) {
            if (i) out << ',';
            out << (source.material_slot_to_definition[ref.first_material_slot + i] - ref.first_material);
        }
        out << "],\"vertices\":[";
        for (std::size_t i = 0; i < ref.vertex_count; ++i) {
            if (i) out << ',';
            write_vec3(out, source.vertices[ref.first_vertex + i]);
        }
        out << "],\"normals\":[";
        if (ref.has_normals) {
            for (std::size_t i = 0; i < ref.vertex_count; ++i) {
                if (i) out << ',';
                write_vec3(out, source.normals[ref.first_vertex + i]);
            }
        }
        out << "],\"vertex_colors_rgba\":[";
        for (std::size_t i = 0; i < ref.color_byte_count; ++i) {
            if (i) out << ',';
            out << static_cast<unsigned int>(source.vertex_colors_rgba[ref.first_color_byte + i]);
        }
        out << "],\"uv_sets\":[";
        for (std::size_t uv = 0; uv < ref.uv_set_count; ++uv) {
            if (uv) out << ',';
            out << '[';
            const auto& values = source.uv_sets[ref.first_uv_set + uv];
            for (std::size_t i = 0; i < values.size(); ++i) {
                if (i) out << ',';
                out << values[i];
            }
            out << ']';
        }
        out << "],\"morph_target_sphere\":[";
        for (std::size_t i = 0; i < ref.morph_target_sphere.size(); ++i) {
            if (i) out << ',';
            out << ref.morph_target_sphere[i];
        }
        out << "],\"struct_triangles\":[";
        for (std::size_t i = 0; i < ref.struct_triangle_count; ++i) {
            if (i) out << ',';
            const SourceTriangleRef& t = source.source_struct_triangles[ref.first_struct_triangle + i];
            out << '[' << t.vertex0 << ',' << t.vertex1 << ',' << t.vertex2
                << ',' << t.material_slot << ','
                << (t.material_definition - ref.first_material) << ']';
        }
        out << "],\"bin_mesh_triangles\":[";
        for (std::size_t i = 0; i < ref.bin_mesh_triangle_count; ++i) {
            if (i) out << ',';
            const SourceTriangleRef& t = source.source_bin_mesh_triangles[ref.first_bin_mesh_triangle + i];
            out << '[' << t.vertex0 << ',' << t.vertex1 << ',' << t.vertex2
                << ',' << t.material_slot << ','
                << (t.material_definition - ref.first_material) << ']';
        }
        out << "],\"bin_mesh_splits\":[";
        for (std::size_t i = 0; i < ref.bin_mesh_split_count; ++i) {
            if (i) out << ',';
            const BinMeshSplitRef& split = source.bin_mesh_splits[ref.first_bin_mesh_split + i];
            out << "{\"material_slot\":" << split.material_slot
                << ",\"material_definition\":" << (split.material_definition - ref.first_material)
                << ",\"face_type\":" << split.face_type
                << ",\"indices\":[";
            for (std::size_t j = 0; j < split.index_count; ++j) {
                if (j) out << ',';
                out << source.bin_mesh_indices[split.first_index + j];
            }
            out << "]}";
        }
        out << "],\"materials\":[";
        for (std::size_t i = 0; i < ref.material_count; ++i) {
            if (i) out << ',';
            const MaterialRef& material = source.materials[ref.first_material + i];
            out << "{\"flags\":" << material.renderware_flags
                << ",\"reserved\":" << material.source_reserved
                << ",\"textured_marker\":" << material.textured_marker
                << ",\"textured\":" << (material.textured ? "true" : "false")
                << ",\"texture_name\":";
            write_json_string(out, material.texture_name);
            out << ",\"color_rgba\":[";
            for (std::size_t c = 0; c < material.color_rgba.size(); ++c) {
                if (c) out << ',';
                out << static_cast<unsigned int>(material.color_rgba[c]);
            }
            out << "],\"ambient\":" << material.ambient
                << ",\"specular\":" << material.specular
                << ",\"diffuse\":" << material.diffuse << '}';
        }
        out << "],\"plugins\":[";
        for (std::size_t i = 0; i < ref.source_plugin_count; ++i) {
            if (i) out << ',';
            const SourcePluginRef& plugin = source.source_plugins[ref.first_source_plugin + i];
            out << "{\"id\":" << plugin.plugin_id
                << ",\"offset\":" << plugin.source_chunk_offset
                << ",\"payload_size\":" << plugin.payload_size
                << ",\"decode_state\":" << static_cast<unsigned int>(plugin.decode_state)
                << ",\"sha256\":\"" << plugin.payload_sha256 << "\"}";
        }
        out << "]}";
    }
    out << "],\"frames\":[";
    for (std::size_t i = 0; i < source.frames.size(); ++i) {
        if (i) out << ',';
        const FrameNode& frame = source.frames[i];
        out << "{\"id\":" << frame.frame_id
            << ",\"parent\":" << frame.parent_frame_id
            << ",\"flags\":" << frame.source_flags
            << ",\"name\":";
        write_json_string(out, frame.name);
        out << ",\"finite\":" << (frame.source_transform_finite ? "true" : "false")
            << ",\"source_transform_bits\":[";
        for (std::size_t j = 0; j < frame.source_transform_bits.size(); ++j) {
            if (j) out << ',';
            out << frame.source_transform_bits[j];
        }
        out << "],\"transform\":[";
        for (std::size_t j = 0; j < frame.local_transform.m.size(); ++j) {
            if (j) out << ',';
            const double value = frame.local_transform.m[j];
            if (std::isfinite(value)) out << value;
            else out << "null";
        }
        out << "]}";
    }
    out << "],\"atomics\":[";
    for (std::size_t i = 0; i < source.atomics.size(); ++i) {
        if (i) out << ',';
        const AtomicRef& atomic = source.atomics[i];
        out << "{\"index\":" << atomic.atomic_index
            << ",\"frame\":" << atomic.frame_id
            << ",\"geometry\":" << atomic.geometry_index
            << ",\"flags\":" << atomic.source_flags
            << ",\"reserved\":" << atomic.source_reserved << '}';
    }
    out << "]}\n";
    return static_cast<bool>(out);
}

inline bool write_col3_canonical(const std::string& path, const col::ColModel& model) {
    std::ofstream out(path, std::ios::binary);
    if (!out) return false;
    out << std::setprecision(17);
    out << "{\"schema\":\"colgen.canonical-col3.v1\","
        << "\"model_name\":\"" << model.model_name << "\","
        << "\"model_id\":" << model.model_id
        << ",\"format\":" << static_cast<unsigned int>(model.format)
        << ",\"bounds_min\":[" << model.bounds_min.x << ',' << model.bounds_min.y << ',' << model.bounds_min.z << ']'
        << ",\"bounds_max\":[" << model.bounds_max.x << ',' << model.bounds_max.y << ',' << model.bounds_max.z << ']'
        << ",\"bounds_center\":[" << model.bounds_center.x << ',' << model.bounds_center.y << ',' << model.bounds_center.z << ']'
        << ",\"bounds_radius\":" << model.bounds_radius
        << ",\"sphere_count\":" << model.spheres.size()
        << ",\"box_count\":" << model.boxes.size()
        << ",\"face_group_count\":0,\"line_count\":0"
        << ",\"expected_header_flags\":"
        << ((model.spheres.empty() && model.boxes.empty() && model.faces.empty() ? 0u : 2u) |
            (model.shadow_faces.empty() ? 0u : 16u))
        << ",\"spheres\":[";
    for (std::size_t i = 0; i < model.spheres.size(); ++i) {
        if (i) out << ',';
        const auto& sphere = model.spheres[i];
        out << "{\"center\":[" << sphere.center.x << ',' << sphere.center.y << ',' << sphere.center.z
            << "],\"radius\":" << sphere.radius << ",\"surface\":["
            << static_cast<unsigned int>(sphere.surface.material) << ','
            << static_cast<unsigned int>(sphere.surface.flag) << ','
            << static_cast<unsigned int>(sphere.surface.brightness) << ','
            << static_cast<unsigned int>(sphere.surface.light) << "]}";
    }
    out << "],\"boxes\":[";
    for (std::size_t i = 0; i < model.boxes.size(); ++i) {
        if (i) out << ',';
        const auto& box = model.boxes[i];
        out << "{\"min\":[" << box.min.x << ',' << box.min.y << ',' << box.min.z
            << "],\"max\":[" << box.max.x << ',' << box.max.y << ',' << box.max.z
            << "],\"surface\":["
            << static_cast<unsigned int>(box.surface.material) << ','
            << static_cast<unsigned int>(box.surface.flag) << ','
            << static_cast<unsigned int>(box.surface.brightness) << ','
            << static_cast<unsigned int>(box.surface.light) << "]}";
    }
    out << "],\"vertices\":[";
    for (std::size_t i = 0; i < model.vertices.size(); ++i) {
        if (i) out << ',';
        write_vec3(out, model.vertices[i]);
    }
    out << "],\"faces\":[";
    for (std::size_t i = 0; i < model.faces.size(); ++i) {
        if (i) out << ',';
        const col::ColFace& face = model.faces[i];
        out << '[' << face.a << ',' << face.b << ',' << face.c << ','
            << static_cast<unsigned int>(face.surface.material) << ','
            << static_cast<unsigned int>(face.surface.flag) << ','
            << static_cast<unsigned int>(face.surface.brightness) << ','
            << static_cast<unsigned int>(face.surface.light) << ']';
    }
    out << "],\"shadow_vertices\":[";
    for (std::size_t i = 0; i < model.shadow_vertices.size(); ++i) {
        if (i) out << ',';
        write_vec3(out, model.shadow_vertices[i]);
    }
    out << "],\"shadow_faces\":[";
    for (std::size_t i = 0; i < model.shadow_faces.size(); ++i) {
        if (i) out << ',';
        const col::ColFace& face = model.shadow_faces[i];
        out << '[' << face.a << ',' << face.b << ',' << face.c << ','
            << static_cast<unsigned int>(face.surface.material) << ','
            << static_cast<unsigned int>(face.surface.flag) << ','
            << static_cast<unsigned int>(face.surface.brightness) << ','
            << static_cast<unsigned int>(face.surface.light) << ']';
    }
    out << "]}\n";
    return static_cast<bool>(out);
}

}  // namespace colgen::test_verification
