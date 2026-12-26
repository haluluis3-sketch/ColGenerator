#include "colgen/dff/dff_geometry_intake.hpp"

#include "colgen/dff/dff_chunk_parser.hpp"

#include <algorithm>
#include <limits>
#include <new>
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

    const DocumentResult decoded = decode_dff_document(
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
        "Immutable DFF intake snapshot: raw Geometry-local positions and decoded topology; no transforms or mesh optimization applied.";

    for (std::size_t frame_index = 0; frame_index < decoded.document.frames.size(); ++frame_index) {
        const Frame& frame = decoded.document.frames[frame_index];
        FrameNode node{};
        node.frame_id = static_cast<std::int32_t>(frame_index);
        node.parent_frame_id = frame.parent_index;
        node.name = "frame_" + std::to_string(frame_index);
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
                                                       data.vertex_colors_rgba.size()) {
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
        identity.renderware_flags = data.flags;
        identity.first_uv_set = static_cast<std::uint32_t>(canonical.uv_sets.size());
        identity.first_color_byte = static_cast<std::uint32_t>(canonical.vertex_colors_rgba.size());
        identity.color_byte_count = static_cast<std::uint32_t>(data.vertex_colors_rgba.size());
        for (std::size_t sphere_index = 0; sphere_index < 4U; ++sphere_index) {
            identity.morph_target_sphere[sphere_index] = data.morph_targets[0].sphere[sphere_index];
        }
        identity.has_normals = data.morph_targets[0].has_normals &&
            data.morph_targets[0].normals_xyz.size() == data.morph_targets[0].positions_xyz.size();
        identity.uv_set_count = data.uv_set_count;
        identity.has_vertex_colors = !data.vertex_colors_rgba.empty();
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
        }
        if (!identity.has_normals) {
            canonical.normals.insert(canonical.normals.end(), data.vertex_count, Vec3d{});
        }
        const std::uint32_t vertex_base = identity.first_vertex;
        if (canonical.materials.size() > std::numeric_limits<std::uint32_t>::max() -
                                             geometry.material_definitions.size()) {
            return fail("Combined material identity exceeds the 32-bit source contract.");
        }
        const std::uint32_t material_base = static_cast<std::uint32_t>(canonical.materials.size());
        for (std::size_t i = 0; i < triangles.size(); ++i) {
            const MeshTriangle& triangle = triangles[i];
            if (triangle.indices[0] >= data.vertex_count ||
                triangle.indices[1] >= data.vertex_count ||
                triangle.indices[2] >= data.vertex_count ||
                bindings[i].material_definition >= geometry.material_definitions.size()) {
                return fail("Decoded triangle or canonical material binding is out of range.");
            }
            canonical.triangles.push_back({
                vertex_base + triangle.indices[0],
                vertex_base + triangle.indices[1],
                vertex_base + triangle.indices[2]
            });
            canonical.triangle_material_indices.push_back(material_base + bindings[i].material_definition);
            canonical.triangle_component_ids.push_back(static_cast<std::uint32_t>(geometry_index));
        }
        for (std::size_t material_index = 0;
             material_index < geometry.material_definitions.size(); ++material_index) {
            canonical.materials.push_back(MaterialRef{
                material_base + static_cast<std::uint32_t>(material_index),
                {},
                false
            });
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
            atomic.geometry_index
        });
    }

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
    result.decoded_document = decoded.document;
    result.geometry_count = static_cast<std::uint32_t>(decoded.document.geometries.size());
    result.atomic_count = static_cast<std::uint32_t>(decoded.document.atomics.size());
    return result;
}

}  // namespace colgen::dff
