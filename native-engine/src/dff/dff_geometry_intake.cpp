#include "colgen/dff/dff_geometry_intake.hpp"

#include "colgen/dff/dff_chunk_parser.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <new>
#include <tuple>
#include <utility>

namespace colgen::dff {
namespace {

constexpr std::uint32_t kClump = 16U;
constexpr std::uint32_t kGeometry = 15U;
constexpr std::uint32_t kGeometryList = 26U;
constexpr std::uint32_t kExtension = 3U;
constexpr std::uint32_t kSkinPlugin = 0x116U;
constexpr std::size_t kMaxSourceVertices = 2'000'000U;
constexpr std::size_t kMaxSourceTriangles = 4'000'000U;
constexpr std::size_t kMaxSourceBinMeshIndices = 12'000'000U;
constexpr std::size_t kMaxSourceBinMeshSplits = 1'000'000U;
constexpr std::size_t kMaxSourceMaterialDefinitions = 1'000'000U;
constexpr std::size_t kMaxSourceMaterialSlots = 2'000'000U;
constexpr std::size_t kMaxSourcePlugins = 1'000'000U;

std::uint32_t normalized_rw_version(std::uint32_t library_id) noexcept {
    if ((library_id & 0xFFFF0000U) != 0U) {
        return ((library_id >> 14U) & 0x3FF00U) |
               ((library_id >> 16U) & 0x3FU) | 0x30000U;
    }
    return library_id << 8U;
}

DffGeometryIntakeResult fail(std::string message) {
    DffGeometryIntakeResult result;
    result.error = std::move(message);
    return result;
}

bool has_skin_plugin(const Chunk& geometry_chunk) {
    for (const Chunk& child : geometry_chunk.children) {
        if (child.type != kExtension) continue;
        for (const Chunk& plugin : child.children) {
            if (plugin.type == kSkinPlugin) return true;
        }
    }
    return false;
}

const Chunk* find_unique_child(const Chunk& parent, std::uint32_t type) {
    const Chunk* found = nullptr;
    for (const Chunk& child : parent.children) {
        if (child.type != type) continue;
        if (found != nullptr) return nullptr;
        found = &child;
    }
    return found;
}

bool range_fits(std::size_t first, std::size_t count, std::size_t size) noexcept {
    return first <= size && count <= size - first;
}

// Preserve the raw plugin inventory even when a format-specific decoder is not available.
SourcePluginDecodeState source_plugin_decode_state(std::uint32_t plugin_id) noexcept {
    if (plugin_id == 0x50eU) return SourcePluginDecodeState::Decoded; // BinMesh
    if (plugin_id == 0x510U || plugin_id == kSkinPlugin) {
        return SourcePluginDecodeState::RecognizedUnsupported;
    }
    return SourcePluginDecodeState::Opaque;
}

bool verify_source_plugin_inventory(const std::vector<const Chunk*>& geometry_chunks,
                                    std::span<const std::uint8_t> bytes,
                                    const CanonicalGeometry& canonical) {
    if (geometry_chunks.size() != canonical.geometries.size()) return false;
    std::size_t cursor = 0U;
    for (std::size_t geometry_index = 0; geometry_index < geometry_chunks.size(); ++geometry_index) {
        const GeometryRef& geometry = canonical.geometries[geometry_index];
        if (geometry.first_source_plugin != cursor) return false;
        const Chunk& source_geometry = *geometry_chunks[geometry_index];
        for (const Chunk& extension : source_geometry.children) {
            if (extension.type != kExtension) continue;
            for (const Chunk& plugin : extension.children) {
                if (cursor >= canonical.source_plugins.size() ||
                    plugin.payload_offset > bytes.size() ||
                    plugin.length > bytes.size() - plugin.payload_offset) return false;
                const SourcePluginRef& projected = canonical.source_plugins[cursor];
                const std::string digest = geometry::compute_sha256_hex(
                    bytes.data() + plugin.payload_offset, plugin.length);
                if (projected.geometry_index != geometry_index ||
                    projected.plugin_id != plugin.type ||
                    projected.source_chunk_offset != plugin.header_offset ||
                    projected.payload_size != plugin.length ||
                    projected.decode_state != source_plugin_decode_state(plugin.type) ||
                    projected.payload_sha256 != digest) return false;
                ++cursor;
            }
        }
        if (geometry.source_plugin_count != cursor - geometry.first_source_plugin) return false;
    }
    return cursor == canonical.source_plugins.size();
}

SourceTriangleRef source_triangle(std::uint32_t geometry_index,
                                  const MeshTriangle& triangle,
                                  const MaterialBinding& binding,
                                  std::uint32_t material_base) {
    return SourceTriangleRef{
        geometry_index,
        triangle.indices[0],
        triangle.indices[1],
        triangle.indices[2],
        binding.material_slot,
        material_base + binding.material_definition
    };
}

bool source_topologies_match(const std::vector<MeshTriangle>& struct_triangles,
                             const std::vector<MaterialBinding>& struct_bindings,
                             const std::vector<MeshTriangle>& bin_mesh_triangles,
                             const std::vector<MaterialBinding>& bin_mesh_bindings) {
    if (struct_triangles.size() != bin_mesh_triangles.size() ||
        struct_bindings.size() != struct_triangles.size() ||
        bin_mesh_bindings.size() != bin_mesh_triangles.size()) return false;

    // STRUCT triangle material words are legacy per-face metadata; BinMesh
    // owns the material-split assignment when present. Compare geometric face
    // identity only, and retain the independent material mappings separately.
    using FaceKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>;
    std::vector<FaceKey> struct_faces;
    std::vector<FaceKey> bin_mesh_faces;
    struct_faces.reserve(struct_triangles.size());
    bin_mesh_faces.reserve(bin_mesh_triangles.size());

    const auto make_face_key = [](const MeshTriangle& triangle) -> FaceKey {
        std::array<std::uint32_t, 3> vertices{
            triangle.indices[0], triangle.indices[1], triangle.indices[2]
        };
        std::sort(vertices.begin(), vertices.end());
        return FaceKey{vertices[0], vertices[1], vertices[2]};
    };
    for (std::size_t i = 0; i < struct_triangles.size(); ++i) {
        const auto& triangle = struct_triangles[i];
        const auto& binding = struct_bindings[i];
        if (binding.material_slot != triangle.material_index) return false;
        struct_faces.push_back(make_face_key(triangle));
    }
    for (std::size_t i = 0; i < bin_mesh_triangles.size(); ++i) {
        const auto& triangle = bin_mesh_triangles[i];
        const auto& binding = bin_mesh_bindings[i];
        if (binding.material_slot != triangle.material_index) return false;
        bin_mesh_faces.push_back(make_face_key(triangle));
    }
    std::sort(struct_faces.begin(), struct_faces.end());
    std::sort(bin_mesh_faces.begin(), bin_mesh_faces.end());
    return struct_faces == bin_mesh_faces;
}

bool verify_projection(const DffDocument& document, const CanonicalGeometry& canonical) {
    if (canonical.frames.size() != document.frames.size() ||
        canonical.geometries.size() != document.geometries.size() ||
        canonical.atomics.size() != document.atomics.size()) return false;

    for (std::size_t i = 0; i < document.frames.size(); ++i) {
        const Frame& source = document.frames[i];
        const FrameNode& projected = canonical.frames[i];
        const std::array<float, 12> expected{
            source.right[0], source.right[1], source.right[2],
            source.up[0], source.up[1], source.up[2],
            source.at[0], source.at[1], source.at[2],
            source.position[0], source.position[1], source.position[2]
        };
        const std::array<std::size_t, 12> matrix_indices{
            0U, 4U, 8U, 1U, 5U, 9U, 2U, 6U, 10U, 12U, 13U, 14U
        };
        if (projected.frame_id != static_cast<std::int32_t>(i) ||
            projected.parent_frame_id != source.parent_index ||
            projected.source_flags != source.flags ||
            projected.source_transform_finite != source.transform_finite ||
            projected.first_non_finite_component != source.first_non_finite_component ||
            projected.first_non_finite_bits != source.first_non_finite_bits) return false;
        for (std::size_t component = 0; component < expected.size(); ++component) {
            const std::uint32_t bits = std::bit_cast<std::uint32_t>(expected[component]);
            if (projected.source_transform_bits[component] != bits) return false;
            const double projected_value = projected.local_transform.m[matrix_indices[component]];
            if (std::isfinite(expected[component])) {
                if (projected_value != static_cast<double>(expected[component])) return false;
            } else if (std::isnan(expected[component])) {
                if (!std::isnan(projected_value)) return false;
            } else if (projected_value != static_cast<double>(expected[component])) {
                return false;
            }
        }
    }

    std::size_t vertex_cursor = 0U;
    std::size_t selected_triangle_cursor = 0U;
    std::size_t struct_triangle_cursor = 0U;
    std::size_t bin_triangle_cursor = 0U;
    std::size_t material_cursor = 0U;
    std::size_t material_slot_cursor = 0U;
    std::size_t split_cursor = 0U;
    std::size_t bin_index_cursor = 0U;
    std::size_t uv_cursor = 0U;
    std::size_t color_cursor = 0U;

    for (std::size_t geometry_index = 0; geometry_index < document.geometries.size(); ++geometry_index) {
        const GeometryDocument& decoded = document.geometries[geometry_index];
        const GeometryData& data = decoded.data;
        const GeometryRef& ref = canonical.geometries[geometry_index];
        if (data.morph_targets.size() != 1U || !data.morph_targets[0].has_positions) return false;
        const MorphTarget& morph = data.morph_targets[0];
        if (!range_fits(material_cursor, decoded.material_definitions.size(), canonical.materials.size()) ||
            !range_fits(material_slot_cursor, decoded.material_definition_for_slot.size(),
                        canonical.material_slot_to_definition.size()) ||
            !range_fits(uv_cursor, data.uv_sets.size(), canonical.uv_sets.size()) ||
            !range_fits(split_cursor, data.bin_mesh_splits.size(), canonical.bin_mesh_splits.size()) ||
            ref.geometry_index != geometry_index || ref.first_vertex != vertex_cursor ||
            ref.vertex_count != data.vertex_count || ref.first_triangle != selected_triangle_cursor ||
            ref.first_uv_set != uv_cursor || ref.first_color_byte != color_cursor ||
            ref.first_material != material_cursor || ref.first_material_slot != material_slot_cursor ||
            ref.first_struct_triangle != struct_triangle_cursor ||
            ref.first_bin_mesh_triangle != bin_triangle_cursor ||
            ref.first_bin_mesh_split != split_cursor || ref.bin_mesh_face_type != data.bin_mesh_face_type ||
            ref.renderware_flags != data.flags || ref.uv_set_count != data.uv_set_count ||
            ref.morph_target_count != data.morph_targets.size() ||
            ref.has_positions != morph.has_positions || ref.has_normals != morph.has_normals ||
            ref.has_bin_mesh != data.has_bin_mesh ||
            ref.bin_mesh_indices_present != data.bin_mesh_indices_present ||
            ref.material_count != decoded.material_definitions.size() ||
            ref.material_slot_count != decoded.material_definition_for_slot.size() ||
            ref.struct_triangle_count != data.struct_triangles.size() ||
            ref.bin_mesh_triangle_count != data.bin_mesh_triangles.size() ||
            ref.bin_mesh_split_count != data.bin_mesh_splits.size()) return false;

        for (std::size_t i = 0; i < 4U; ++i) {
            if (ref.morph_target_sphere[i] != morph.sphere[i]) return false;
        }
        if (!range_fits(vertex_cursor, data.vertex_count, canonical.vertices.size()) ||
            morph.positions_xyz.size() != static_cast<std::size_t>(data.vertex_count) * 3U) return false;
        for (std::size_t vertex = 0; vertex < data.vertex_count; ++vertex) {
            const Vec3d& projected = canonical.vertices[vertex_cursor + vertex];
            const std::size_t base = vertex * 3U;
            if (projected.x != morph.positions_xyz[base] ||
                projected.y != morph.positions_xyz[base + 1U] ||
                projected.z != morph.positions_xyz[base + 2U]) return false;
        }

        if (morph.has_normals) {
            if (morph.normals_xyz.size() != static_cast<std::size_t>(data.vertex_count) * 3U ||
                !range_fits(vertex_cursor, data.vertex_count, canonical.normals.size())) return false;
            for (std::size_t vertex = 0; vertex < data.vertex_count; ++vertex) {
                const Vec3d& projected = canonical.normals[vertex_cursor + vertex];
                const std::size_t base = vertex * 3U;
                if (projected.x != morph.normals_xyz[base] ||
                    projected.y != morph.normals_xyz[base + 1U] ||
                    projected.z != morph.normals_xyz[base + 2U]) return false;
            }
        } else {
            if (!range_fits(vertex_cursor, data.vertex_count, canonical.normals.size())) return false;
            for (std::size_t vertex = 0; vertex < data.vertex_count; ++vertex) {
                const Vec3d& projected = canonical.normals[vertex_cursor + vertex];
                if (projected.x != 0.0 || projected.y != 0.0 || projected.z != 0.0) return false;
            }
        }

        if (decoded.material_definition_for_slot.size() != decoded.materials.size()) return false;
        for (std::size_t slot = 0; slot < decoded.material_definition_for_slot.size(); ++slot) {
            const std::uint32_t definition = decoded.material_definition_for_slot[slot];
            if (definition >= decoded.material_definitions.size() ||
                material_slot_cursor + slot >= canonical.material_slot_to_definition.size() ||
                canonical.material_slot_to_definition[material_slot_cursor + slot] !=
                    material_cursor + definition) return false;
        }
        for (std::size_t material_index = 0; material_index < decoded.material_definitions.size(); ++material_index) {
            const Material& source = decoded.material_definitions[material_index];
            const MaterialRef& projected = canonical.materials[material_cursor + material_index];
            if (projected.material_index != material_cursor + material_index ||
                projected.source_geometry_index != geometry_index ||
                projected.source_definition_index != material_index ||
                projected.renderware_flags != source.flags ||
                projected.source_reserved != source.reserved ||
                projected.textured_marker != source.textured_marker ||
                projected.texture_name != source.texture_name ||
                projected.texture_mask_name != source.texture_mask_name ||
                projected.texture_filter_addressing != source.texture_filter_addressing ||
                projected.color_rgba != source.color_rgba ||
                projected.textured != source.textured ||
                projected.ambient != source.ambient ||
                projected.specular != source.specular ||
                projected.diffuse != source.diffuse ||
                projected.has_alpha != (source.color_rgba[3] != 255U)) return false;
        }

        if (data.uv_sets.size() != ref.uv_set_count) return false;
        for (std::size_t set = 0; set < data.uv_sets.size(); ++set) {
            if (uv_cursor + set >= canonical.uv_sets.size() ||
                canonical.uv_sets[uv_cursor + set] != data.uv_sets[set] ||
                data.uv_sets[set].size() != static_cast<std::size_t>(data.vertex_count) * 2U) return false;
        }
        if (canonical.vertex_colors_rgba.size() < color_cursor + data.vertex_colors_rgba.size()) return false;
        for (std::size_t byte = 0; byte < data.vertex_colors_rgba.size(); ++byte) {
            if (canonical.vertex_colors_rgba[color_cursor + byte] != data.vertex_colors_rgba[byte]) return false;
        }
        if (ref.color_byte_count != data.vertex_colors_rgba.size() ||
            ref.has_vertex_colors != !data.vertex_colors_rgba.empty()) return false;

        const auto verify_source_triangles = [&](const std::vector<MeshTriangle>& input,
                                                 const std::vector<MaterialBinding>& bindings,
                                                 const std::vector<SourceTriangleRef>& output,
                                                 std::size_t first) {
            if (bindings.size() != input.size() || !range_fits(first, input.size(), output.size())) return false;
            for (std::size_t i = 0; i < input.size(); ++i) {
                const MeshTriangle& triangle = input[i];
                const MaterialBinding& binding = bindings[i];
                const SourceTriangleRef& projected = output[first + i];
                if (binding.material_slot != triangle.material_index ||
                    binding.material_definition >= decoded.material_definitions.size() ||
                    projected.geometry_index != geometry_index ||
                    projected.vertex0 != triangle.indices[0] ||
                    projected.vertex1 != triangle.indices[1] ||
                    projected.vertex2 != triangle.indices[2] ||
                    projected.material_slot != triangle.material_index ||
                    projected.material_definition != material_cursor + binding.material_definition) return false;
            }
            return true;
        };
        if (!verify_source_triangles(data.struct_triangles, decoded.struct_triangle_material_bindings,
                                     canonical.source_struct_triangles, struct_triangle_cursor) ||
            !verify_source_triangles(data.bin_mesh_triangles, decoded.bin_mesh_triangle_material_bindings,
                                     canonical.source_bin_mesh_triangles, bin_triangle_cursor)) return false;

        const bool use_bin_mesh = data.has_bin_mesh && data.bin_mesh_indices_present;
        const std::vector<MeshTriangle>& selected = use_bin_mesh ? data.bin_mesh_triangles : data.struct_triangles;
        const std::vector<MaterialBinding>& selected_bindings =
            use_bin_mesh ? decoded.bin_mesh_triangle_material_bindings : decoded.struct_triangle_material_bindings;
        if (selected.empty() || selected_bindings.size() != selected.size() ||
            !range_fits(selected_triangle_cursor, selected.size(), canonical.triangles.size()) ||
            !range_fits(selected_triangle_cursor, selected.size(), canonical.triangle_material_indices.size()) ||
            !range_fits(selected_triangle_cursor, selected.size(), canonical.triangle_material_slots.size()) ||
            !range_fits(selected_triangle_cursor, selected.size(),
                        canonical.triangle_material_local_definitions.size()) ||
            !range_fits(selected_triangle_cursor, selected.size(),
                        canonical.triangle_component_ids.size())) return false;
        for (std::size_t i = 0; i < selected.size(); ++i) {
            const MeshTriangle& triangle = selected[i];
            const MaterialBinding& binding = selected_bindings[i];
            const TriangleIndices& projected = canonical.triangles[selected_triangle_cursor + i];
            if (binding.material_slot != triangle.material_index ||
                projected.i0 != vertex_cursor + triangle.indices[0] ||
                projected.i1 != vertex_cursor + triangle.indices[1] ||
                projected.i2 != vertex_cursor + triangle.indices[2] ||
                canonical.triangle_material_slots[selected_triangle_cursor + i] != triangle.material_index ||
                canonical.triangle_material_indices[selected_triangle_cursor + i] !=
                    material_cursor + binding.material_definition ||
                canonical.triangle_material_local_definitions[selected_triangle_cursor + i] !=
                    binding.material_definition ||
                canonical.triangle_component_ids[selected_triangle_cursor + i] != geometry_index) return false;
        }

        if (decoded.bin_mesh_split_material_bindings.size() != data.bin_mesh_splits.size()) return false;
        for (std::size_t split_index = 0; split_index < data.bin_mesh_splits.size(); ++split_index) {
            const MeshSplit& source = data.bin_mesh_splits[split_index];
            const MaterialBinding& binding = decoded.bin_mesh_split_material_bindings[split_index];
            const BinMeshSplitRef& projected = canonical.bin_mesh_splits[split_cursor + split_index];
            if (binding.material_slot != source.material_index ||
                binding.material_definition >= decoded.material_definitions.size() ||
                projected.geometry_index != geometry_index ||
                projected.material_slot != source.material_index ||
                projected.material_definition != material_cursor + binding.material_definition ||
                projected.face_type != data.bin_mesh_face_type ||
                projected.declared_index_count != source.declared_index_count ||
                projected.index_count != source.indices.size() ||
                projected.first_index != bin_index_cursor ||
                !range_fits(bin_index_cursor, source.indices.size(), canonical.bin_mesh_indices.size())) return false;
            for (std::size_t index = 0; index < source.indices.size(); ++index) {
                if (canonical.bin_mesh_indices[bin_index_cursor + index] != source.indices[index]) return false;
            }
            bin_index_cursor += source.indices.size();
        }

        vertex_cursor += data.vertex_count;
        selected_triangle_cursor += selected.size();
        struct_triangle_cursor += data.struct_triangles.size();
        bin_triangle_cursor += data.bin_mesh_triangles.size();
        material_cursor += decoded.material_definitions.size();
        material_slot_cursor += decoded.material_definition_for_slot.size();
        split_cursor += data.bin_mesh_splits.size();
        uv_cursor += data.uv_sets.size();
        color_cursor += data.vertex_colors_rgba.size();
    }

    if (vertex_cursor != canonical.vertices.size() ||
        selected_triangle_cursor != canonical.triangles.size() ||
        struct_triangle_cursor != canonical.source_struct_triangles.size() ||
        bin_triangle_cursor != canonical.source_bin_mesh_triangles.size() ||
        material_cursor != canonical.materials.size() ||
        material_slot_cursor != canonical.material_slot_to_definition.size() ||
        split_cursor != canonical.bin_mesh_splits.size() ||
        bin_index_cursor != canonical.bin_mesh_indices.size() ||
        uv_cursor != canonical.uv_sets.size() ||
        color_cursor != canonical.vertex_colors_rgba.size()) return false;

    for (std::size_t i = 0; i < document.atomics.size(); ++i) {
        const Atomic& source = document.atomics[i];
        const AtomicRef& projected = canonical.atomics[i];
        if (projected.atomic_index != i || projected.frame_id != static_cast<std::int32_t>(source.frame_index) ||
            projected.geometry_index != source.geometry_index || projected.source_flags != source.flags ||
            projected.source_reserved != source.reserved) return false;
    }
    return true;
}

}  // namespace

DffGeometryIntakeResult intake_dff_geometry(
    std::span<const std::uint8_t> bytes, const std::string& source_name,
    const ParseLimits& parse_limits, const GeometryLimits& geometry_limits,
    const DocumentLimits& document_limits) {
    if (bytes.empty()) return fail("DFF intake rejected an empty source file.");
    if (source_name.empty()) return fail("DFF intake requires a non-empty source name.");

    const ParseResult parsed = parse_dff_chunks(bytes, parse_limits);
    if (!parsed.ok()) {
        return fail(std::string("DFF chunk parsing failed: ") + to_string(parsed.error) +
                    " — " + parsed.message);
    }

    const Chunk* clump = nullptr;
    for (const Chunk& root : parsed.roots) {
        if (root.type != kClump) continue;
        if (clump != nullptr) return fail("DFF intake found multiple CLUMP roots.");
        clump = &root;
    }
    if (clump == nullptr) return fail("DFF intake found no CLUMP root.");

    DocumentResult decoded = decode_dff_document(
        *clump, bytes, geometry_limits, document_limits);
    if (!decoded.ok()) {
        return fail(std::string("DFF document decoding failed: ") +
                    to_string(decoded.error) + " — " + decoded.message);
    }
    const Chunk* geometry_list = find_unique_child(*clump, kGeometryList);
    if (geometry_list == nullptr) return fail("DFF GeometryList is missing or duplicated.");

    std::vector<const Chunk*> geometry_chunks;
    for (const Chunk& child : geometry_list->children) {
        if (child.type == kGeometry) geometry_chunks.push_back(&child);
    }
    if (geometry_chunks.size() != decoded.document.geometries.size()) {
        return fail("Decoded Geometry count does not match source Geometry chunks.");
    }
    if (decoded.document.geometries.empty() || decoded.document.atomics.empty()) {
        return fail("DFF contains no collision-addressable Geometry or Atomic records.");
    }

    CanonicalGeometry canonical{};
    canonical.model_name = source_name;
    canonical.geometry_kind = GeometryKind::StandardGeometry;
    canonical.validation_status = ValidationStatus::Valid;
    canonical.validation_level = ValidationLevel::L1_BinaryIntegrity;
    canonical.traceability.source_name = source_name;
    canonical.traceability.rw_version = normalized_rw_version(clump->library_id);
    canonical.traceability.chunk_offset = static_cast<std::uint32_t>(
        std::min<std::size_t>(clump->header_offset,
                              std::numeric_limits<std::uint32_t>::max()));
    canonical.traceability.decision_note =
        "Immutable DFF intake snapshot: exact decoded source attributes and both source topologies; no transforms or mesh optimization applied.";

    canonical.frames.reserve(decoded.document.frames.size());
    for (std::size_t frame_index = 0; frame_index < decoded.document.frames.size(); ++frame_index) {
        const Frame& frame = decoded.document.frames[frame_index];
        FrameNode node{};
        node.frame_id = static_cast<std::int32_t>(frame_index);
        node.parent_frame_id = frame.parent_index;
        // Frame names are not decoded by the current DFF document parser.
        // Keep the field empty rather than inventing a source name.
        node.local_transform.m[0] = frame.right[0];
        node.local_transform.m[1] = frame.up[0];
        node.local_transform.m[2] = frame.at[0];
        node.local_transform.m[4] = frame.right[1];
        node.local_transform.m[5] = frame.up[1];
        node.local_transform.m[6] = frame.at[1];
        node.local_transform.m[8] = frame.right[2];
        node.local_transform.m[9] = frame.up[2];
        node.local_transform.m[10] = frame.at[2];
        node.local_transform.m[12] = frame.position[0];
        node.local_transform.m[13] = frame.position[1];
        node.local_transform.m[14] = frame.position[2];
        node.source_flags = frame.flags;
        const std::array<float, 12> source_values{
            frame.right[0], frame.right[1], frame.right[2],
            frame.up[0], frame.up[1], frame.up[2],
            frame.at[0], frame.at[1], frame.at[2],
            frame.position[0], frame.position[1], frame.position[2]
        };
        for (std::size_t component = 0; component < source_values.size(); ++component) {
            node.source_transform_bits[component] =
                std::bit_cast<std::uint32_t>(source_values[component]);
        }
        node.source_transform_finite = frame.transform_finite;
        node.first_non_finite_component = frame.first_non_finite_component;
        node.first_non_finite_bits = frame.first_non_finite_bits;
        canonical.frames.push_back(std::move(node));
    }

    for (std::size_t geometry_index = 0;
         geometry_index < decoded.document.geometries.size(); ++geometry_index) {
        const GeometryDocument& geometry = decoded.document.geometries[geometry_index];
        const GeometryData& data = geometry.data;
        if (geometry.geometry_error != ParseError::None || data.native_geometry ||
            has_skin_plugin(*geometry_chunks[geometry_index])) {
            return fail("DFF intake supports only decoded non-native, non-skinned Geometry.");
        }
        if (data.morph_targets.size() != 1U || !data.morph_targets[0].has_positions ||
            data.morph_targets[0].positions_xyz.size() !=
                static_cast<std::size_t>(data.vertex_count) * 3U) {
            return fail("DFF intake requires one complete position-bearing morph target per Geometry.");
        }

        const std::vector<MeshTriangle>& triangles =
            data.has_bin_mesh && data.bin_mesh_indices_present
                ? data.bin_mesh_triangles : data.struct_triangles;
        const std::vector<MaterialBinding>& bindings =
            data.has_bin_mesh && data.bin_mesh_indices_present
                ? geometry.bin_mesh_triangle_material_bindings
                : geometry.struct_triangle_material_bindings;
        if (triangles.empty() || bindings.size() != triangles.size()) {
            return fail("Geometry triangle topology and material bindings are incomplete.");
        }
        if (data.vertex_count > kMaxSourceVertices ||
            triangles.size() > kMaxSourceTriangles ||
            canonical.vertices.size() > kMaxSourceVertices - data.vertex_count ||
            canonical.triangles.size() > kMaxSourceTriangles - triangles.size() ||
            canonical.vertices.size() > std::numeric_limits<std::uint32_t>::max() - data.vertex_count ||
            canonical.triangles.size() > std::numeric_limits<std::uint32_t>::max() - triangles.size() ||
            canonical.uv_sets.size() > std::numeric_limits<std::uint32_t>::max() - data.uv_sets.size() ||
            canonical.vertex_colors_rgba.size() > std::numeric_limits<std::uint32_t>::max() -
                                                       data.vertex_colors_rgba.size() ||
            data.struct_triangles.size() > kMaxSourceTriangles ||
            data.bin_mesh_triangles.size() > kMaxSourceTriangles ||
            canonical.source_struct_triangles.size() > kMaxSourceTriangles - data.struct_triangles.size() ||
            canonical.source_bin_mesh_triangles.size() > kMaxSourceTriangles - data.bin_mesh_triangles.size() ||
            data.bin_mesh_splits.size() > kMaxSourceBinMeshSplits ||
            canonical.bin_mesh_splits.size() > kMaxSourceBinMeshSplits - data.bin_mesh_splits.size() ||
            geometry.material_definitions.size() > kMaxSourceMaterialDefinitions ||
            canonical.materials.size() > kMaxSourceMaterialDefinitions -
                                             geometry.material_definitions.size() ||
            geometry.material_definition_for_slot.size() > kMaxSourceMaterialSlots ||
            canonical.material_slot_to_definition.size() > kMaxSourceMaterialSlots -
                                                               geometry.material_definition_for_slot.size() ||
            data.bin_mesh_splits.size() > std::numeric_limits<std::uint32_t>::max() ||
            canonical.bin_mesh_splits.size() > std::numeric_limits<std::uint32_t>::max() -
                                                   data.bin_mesh_splits.size() ||
            canonical.bin_mesh_indices.size() > std::numeric_limits<std::uint32_t>::max() ||
            canonical.source_struct_triangles.size() > std::numeric_limits<std::uint32_t>::max() -
                                                          data.struct_triangles.size() ||
            canonical.source_bin_mesh_triangles.size() > std::numeric_limits<std::uint32_t>::max() -
                                                             data.bin_mesh_triangles.size() ||
            canonical.materials.size() > std::numeric_limits<std::uint32_t>::max() -
                                             geometry.material_definitions.size() ||
            canonical.material_slot_to_definition.size() > std::numeric_limits<std::uint32_t>::max() -
                                                               geometry.material_definition_for_slot.size()) {
            return fail("Combined DFF source arrays exceed configured intake or 32-bit identity limits.");
        }

        GeometryRef identity{};
        identity.geometry_index = static_cast<std::uint32_t>(geometry_index);
        identity.first_vertex = static_cast<std::uint32_t>(canonical.vertices.size());
        identity.vertex_count = data.vertex_count;
        identity.first_triangle = static_cast<std::uint32_t>(canonical.triangles.size());
        identity.triangle_count = static_cast<std::uint32_t>(triangles.size());
        identity.source_chunk_offset = static_cast<std::uint32_t>(
            std::min<std::size_t>(geometry_chunks[geometry_index]->header_offset,
                                  std::numeric_limits<std::uint32_t>::max()));
        identity.first_source_plugin = static_cast<std::uint32_t>(canonical.source_plugins.size());
        for (const Chunk& extension : geometry_chunks[geometry_index]->children) {
            if (extension.type != kExtension) continue;
            for (const Chunk& plugin : extension.children) {
                if (canonical.source_plugins.size() >= kMaxSourcePlugins ||
                    canonical.source_plugins.size() >= std::numeric_limits<std::uint32_t>::max() ||
                    plugin.payload_offset > bytes.size() ||
                    plugin.length > bytes.size() - plugin.payload_offset) {
                    return fail("Geometry source plugin inventory exceeds limits or references an invalid payload range.");
                }
                SourcePluginRef plugin_ref{};
                plugin_ref.geometry_index = static_cast<std::uint32_t>(geometry_index);
                plugin_ref.plugin_id = plugin.type;
                plugin_ref.source_chunk_offset = plugin.header_offset;
                plugin_ref.payload_size = plugin.length;
                plugin_ref.decode_state = source_plugin_decode_state(plugin.type);
                plugin_ref.payload_sha256 = geometry::compute_sha256_hex(
                    bytes.data() + plugin.payload_offset, plugin.length);
                canonical.source_plugins.push_back(std::move(plugin_ref));
            }
        }
        identity.source_plugin_count = static_cast<std::uint32_t>(
            canonical.source_plugins.size() - identity.first_source_plugin);
        identity.renderware_flags = data.flags;
        identity.first_uv_set = static_cast<std::uint32_t>(canonical.uv_sets.size());
        identity.first_color_byte = static_cast<std::uint32_t>(canonical.vertex_colors_rgba.size());
        identity.color_byte_count = static_cast<std::uint32_t>(data.vertex_colors_rgba.size());
        identity.first_material = static_cast<std::uint32_t>(canonical.materials.size());
        identity.material_count = static_cast<std::uint32_t>(geometry.material_definitions.size());
        identity.first_material_slot = static_cast<std::uint32_t>(canonical.material_slot_to_definition.size());
        identity.material_slot_count = static_cast<std::uint32_t>(geometry.material_definition_for_slot.size());
        identity.first_struct_triangle = static_cast<std::uint32_t>(canonical.source_struct_triangles.size());
        identity.struct_triangle_count = static_cast<std::uint32_t>(data.struct_triangles.size());
        identity.first_bin_mesh_triangle = static_cast<std::uint32_t>(canonical.source_bin_mesh_triangles.size());
        identity.bin_mesh_triangle_count = static_cast<std::uint32_t>(data.bin_mesh_triangles.size());
        identity.first_bin_mesh_split = static_cast<std::uint32_t>(canonical.bin_mesh_splits.size());
        identity.bin_mesh_split_count = static_cast<std::uint32_t>(data.bin_mesh_splits.size());
        identity.bin_mesh_face_type = data.bin_mesh_face_type;
        identity.morph_target_count = static_cast<std::uint32_t>(data.morph_targets.size());
        identity.has_positions = data.morph_targets[0].has_positions;
        identity.has_bin_mesh = data.has_bin_mesh;
        identity.bin_mesh_indices_present = data.bin_mesh_indices_present;
        identity.morph_target_sphere = {
            data.morph_targets[0].sphere[0], data.morph_targets[0].sphere[1],
            data.morph_targets[0].sphere[2], data.morph_targets[0].sphere[3]
        };
        identity.has_normals = data.morph_targets[0].has_normals;
        identity.uv_set_count = data.uv_set_count;
        identity.has_vertex_colors = !data.vertex_colors_rgba.empty();
        if (data.vertex_colors_rgba.size() != 0U &&
            data.vertex_colors_rgba.size() != static_cast<std::size_t>(data.vertex_count) * 4U) {
            return fail("Decoded prelight color count does not equal vertexCount * 4.");
        }
        if (data.uv_sets.size() != data.uv_set_count) {
            return fail("Decoded UV set count does not match Geometry UV metadata.");
        }
        if (data.morph_targets[0].has_normals &&
            data.morph_targets[0].normals_xyz.size() != static_cast<std::size_t>(data.vertex_count) * 3U) {
            return fail("Decoded normal count does not equal vertexCount * 3.");
        }
        canonical.geometries.push_back(identity);

        const auto& positions = data.morph_targets[0].positions_xyz;
        canonical.uv_sets.insert(canonical.uv_sets.end(), data.uv_sets.begin(), data.uv_sets.end());
        canonical.vertex_colors_rgba.insert(canonical.vertex_colors_rgba.end(),
            data.vertex_colors_rgba.begin(), data.vertex_colors_rgba.end());
        for (std::size_t i = 0; i < positions.size(); i += 3U) {
            canonical.vertices.push_back({positions[i], positions[i + 1U], positions[i + 2U]});
        }
        if (identity.has_normals) {
            const auto& normals = data.morph_targets[0].normals_xyz;
            for (std::size_t i = 0; i < normals.size(); i += 3U) {
                canonical.normals.push_back({normals[i], normals[i + 1U], normals[i + 2U]});
            }
        } else {
            canonical.normals.insert(canonical.normals.end(), data.vertex_count, Vec3d{});
        }

        const std::uint32_t vertex_base = identity.first_vertex;
        const std::uint32_t material_base = identity.first_material;
        for (std::size_t i = 0; i < geometry.material_definition_for_slot.size(); ++i) {
            const std::uint32_t definition = geometry.material_definition_for_slot[i];
            if (definition >= geometry.material_definitions.size()) {
                return fail("MaterialList slot references a missing canonical material definition.");
            }
            canonical.material_slot_to_definition.push_back(material_base + definition);
        }
        for (std::size_t material_index = 0;
             material_index < geometry.material_definitions.size(); ++material_index) {
            const Material& source = geometry.material_definitions[material_index];
            MaterialRef material{};
            material.material_index = material_base + static_cast<std::uint32_t>(material_index);
            material.source_geometry_index = static_cast<std::uint32_t>(geometry_index);
            material.source_definition_index = static_cast<std::uint32_t>(material_index);
            material.renderware_flags = source.flags;
            material.source_reserved = source.reserved;
            material.textured_marker = source.textured_marker;
            material.texture_name = source.texture_name;
            material.texture_mask_name = source.texture_mask_name;
            material.texture_filter_addressing = source.texture_filter_addressing;
            material.color_rgba = source.color_rgba;
            material.textured = source.textured;
            material.ambient = source.ambient;
            material.specular = source.specular;
            material.diffuse = source.diffuse;
            material.has_alpha = source.color_rgba[3] != 255U;
            canonical.materials.push_back(std::move(material));
        }

        const auto append_source_triangles = [&](const std::vector<MeshTriangle>& input,
                                                 const std::vector<MaterialBinding>& material_bindings,
                                                 std::vector<SourceTriangleRef>& output) -> bool {
            if (input.size() != material_bindings.size()) return false;
            for (std::size_t i = 0; i < input.size(); ++i) {
                const MeshTriangle& triangle = input[i];
                const MaterialBinding& binding = material_bindings[i];
                if (binding.material_slot != triangle.material_index ||
                    binding.material_definition >= geometry.material_definitions.size() ||
                    triangle.indices[0] >= data.vertex_count ||
                    triangle.indices[1] >= data.vertex_count ||
                    triangle.indices[2] >= data.vertex_count) return false;
                output.push_back(source_triangle(static_cast<std::uint32_t>(geometry_index),
                                                 triangle, binding, material_base));
            }
            return true;
        };
        if (!append_source_triangles(data.struct_triangles, geometry.struct_triangle_material_bindings,
                                     canonical.source_struct_triangles) ||
            !append_source_triangles(data.bin_mesh_triangles, geometry.bin_mesh_triangle_material_bindings,
                                     canonical.source_bin_mesh_triangles)) {
            return fail("Source STRUCT/BinMesh triangles do not match decoded material slots or vertex bounds.");
        }
        // BinMesh is the material-split render topology and takes precedence
        // downstream. STRUCT and BinMesh may encode opposite winding for the
        // same face, so compare undirected vertex triples and resolved material
        // definitions while retaining each source winding in the audit record.
        if (data.has_bin_mesh && data.bin_mesh_indices_present &&
            !source_topologies_match(data.struct_triangles,
                                     geometry.struct_triangle_material_bindings,
                                     data.bin_mesh_triangles,
                                     geometry.bin_mesh_triangle_material_bindings)) {
            return fail("DFF STRUCT/BinMesh topology parity failed: undirected face identities or triangle multiplicities differ.");
        }

        if (geometry.bin_mesh_split_material_bindings.size() != data.bin_mesh_splits.size()) {
            return fail("BinMesh split material bindings do not match split count.");
        }
        for (std::size_t split_index = 0; split_index < data.bin_mesh_splits.size(); ++split_index) {
            const MeshSplit& split = data.bin_mesh_splits[split_index];
            const MaterialBinding& binding = geometry.bin_mesh_split_material_bindings[split_index];
            if (binding.material_slot != split.material_index ||
                binding.material_definition >= geometry.material_definitions.size() ||
                split.indices.size() != split.declared_index_count ||
                split.indices.size() > kMaxSourceBinMeshIndices ||
                canonical.bin_mesh_indices.size() > kMaxSourceBinMeshIndices - split.indices.size() ||
                canonical.bin_mesh_indices.size() > std::numeric_limits<std::uint32_t>::max() -
                                                        split.indices.size()) {
                return fail("BinMesh split indices or material binding violate source intake limits.");
            }
            BinMeshSplitRef split_ref{};
            split_ref.geometry_index = static_cast<std::uint32_t>(geometry_index);
            split_ref.material_slot = split.material_index;
            split_ref.material_definition = material_base + binding.material_definition;
            split_ref.face_type = data.bin_mesh_face_type;
            split_ref.first_index = static_cast<std::uint32_t>(canonical.bin_mesh_indices.size());
            split_ref.index_count = static_cast<std::uint32_t>(split.indices.size());
            split_ref.declared_index_count = split.declared_index_count;
            canonical.bin_mesh_splits.push_back(split_ref);
            canonical.bin_mesh_indices.insert(canonical.bin_mesh_indices.end(),
                                              split.indices.begin(), split.indices.end());
        }

        for (std::size_t i = 0; i < triangles.size(); ++i) {
            const MeshTriangle& triangle = triangles[i];
            const MaterialBinding& binding = bindings[i];
            if (binding.material_slot != triangle.material_index ||
                binding.material_definition >= geometry.material_definitions.size() ||
                triangle.indices[0] >= data.vertex_count ||
                triangle.indices[1] >= data.vertex_count ||
                triangle.indices[2] >= data.vertex_count) {
                return fail("Decoded collision topology references an invalid vertex or material slot.");
            }
            canonical.triangles.push_back({
                vertex_base + triangle.indices[0],
                vertex_base + triangle.indices[1],
                vertex_base + triangle.indices[2]
            });
            canonical.triangle_material_indices.push_back(material_base + binding.material_definition);
            canonical.triangle_material_slots.push_back(binding.material_slot);
            canonical.triangle_material_local_definitions.push_back(binding.material_definition);
            canonical.triangle_component_ids.push_back(static_cast<std::uint32_t>(geometry_index));
        }
    }

    for (std::size_t atomic_index = 0; atomic_index < decoded.document.atomics.size(); ++atomic_index) {
        const Atomic& atomic = decoded.document.atomics[atomic_index];
        if (atomic.frame_index >= decoded.document.frames.size() ||
            atomic.geometry_index >= decoded.document.geometries.size()) {
            return fail("Atomic identity references a missing Frame or Geometry.");
        }
        canonical.atomics.push_back(AtomicRef{
            static_cast<std::uint32_t>(atomic_index),
            static_cast<std::int32_t>(atomic.frame_index),
            atomic.geometry_index,
            atomic.flags,
            atomic.reserved
        });
    }

    const auto source_offset_u32 = [](std::size_t offset) noexcept {
        return static_cast<std::uint32_t>(
            std::min<std::size_t>(offset, std::numeric_limits<std::uint32_t>::max()));
    };
    if (canonical.traceability.rw_version != normalized_rw_version(clump->library_id) ||
        canonical.traceability.chunk_offset != source_offset_u32(clump->header_offset)) {
        return fail("DFF intake provenance parity check failed: CLUMP version or source offset changed during projection.");
    }
    for (std::size_t geometry_index = 0; geometry_index < geometry_chunks.size(); ++geometry_index) {
        if (canonical.geometries[geometry_index].source_chunk_offset !=
            source_offset_u32(geometry_chunks[geometry_index]->header_offset)) {
            return fail("DFF intake provenance parity check failed: Geometry source chunk offset changed during projection.");
        }
    }

    if (!verify_projection(decoded.document, canonical)) {
        return fail("DFF intake projection parity check failed: SourceGeometry differs from decoded source data.");
    }
    if (!verify_source_plugin_inventory(geometry_chunks, bytes, canonical)) {
        return fail("DFF intake source-metadata parity check failed: Geometry plugin IDs, offsets, payload sizes, decode states, or payload SHA-256 digests differ from the source chunk tree.");
    }

    const std::uint32_t geometry_count =
        static_cast<std::uint32_t>(decoded.document.geometries.size());
    const std::uint32_t atomic_count =
        static_cast<std::uint32_t>(decoded.document.atomics.size());
    // SourceGeometry now owns the only collision-facing copy of Frame/Atomic
    // identity. Release the full decoder payload before hashing/finalizing it.
    std::vector<GeometryDocument>().swap(decoded.document.geometries);
    std::vector<Frame>().swap(decoded.document.frames);
    std::vector<Atomic>().swap(decoded.document.atomics);

    geometry::SourceDescriptor descriptor{};
    descriptor.source_name = source_name;
    descriptor.source_content_sha256 = geometry::compute_sha256_hex(bytes.data(), bytes.size());
    descriptor.source_byte_size = static_cast<std::uint64_t>(bytes.size());
    descriptor.rw_version = normalized_rw_version(clump->library_id);
    const geometry::SourceGeometry source =
        geometry::make_source_geometry(std::move(canonical), std::move(descriptor));

    DffGeometryIntakeResult result;
    result.ok = true;
    result.source = std::make_shared<const geometry::SourceGeometry>(source);
    result.geometry_count = geometry_count;
    result.atomic_count = atomic_count;
    return result;
}

}  // namespace colgen::dff
