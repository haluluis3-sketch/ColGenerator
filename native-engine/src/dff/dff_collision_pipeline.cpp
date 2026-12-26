#include "colgen/dff/dff_collision_pipeline.hpp"

#include "colgen/basic_collision_generator.hpp"
#include "colgen/dff/dff_chunk_parser.hpp"
#include "colgen/dff/dff_document_model.hpp"
#include "colgen/geometry_reconstruction.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace colgen::dff {
namespace {

constexpr std::uint32_t kClump = 16U;
constexpr std::uint32_t kGeometryList = 26U;
constexpr std::uint32_t kGeometry = 15U;
constexpr std::uint32_t kExtension = 3U;
constexpr std::uint32_t kSkinPlugin = 0x116U;
constexpr std::size_t kMaxExpandedVertices = 2'000'000U;
constexpr std::size_t kMaxExpandedTriangles = 4'000'000U;

struct Transform {
    double basis[3][3]{
        {1.0, 0.0, 0.0},
        {0.0, 1.0, 0.0},
        {0.0, 0.0, 1.0}
    };
    colgen::Vec3d translation{};
};

DffCollisionPipelineResult failure(std::string message) {
    DffCollisionPipelineResult result;
    result.error = std::move(message);
    return result;
}

colgen::Vec3d apply(const Transform& transform, const colgen::Vec3d& point) {
    return {
        transform.basis[0][0] * point.x + transform.basis[0][1] * point.y +
            transform.basis[0][2] * point.z + transform.translation.x,
        transform.basis[1][0] * point.x + transform.basis[1][1] * point.y +
            transform.basis[1][2] * point.z + transform.translation.y,
        transform.basis[2][0] * point.x + transform.basis[2][1] * point.y +
            transform.basis[2][2] * point.z + transform.translation.z
    };
}

Transform local_transform(const Frame& frame) {
    Transform result;
    for (std::size_t row = 0; row < 3U; ++row) {
        result.basis[row][0] = frame.right[row];
        result.basis[row][1] = frame.up[row];
        result.basis[row][2] = frame.at[row];
    }
    result.translation = {
        frame.position[0], frame.position[1], frame.position[2]
    };
    return result;
}

Transform compose(const Transform& parent, const Transform& local) {
    Transform result;
    for (std::size_t row = 0; row < 3U; ++row) {
        for (std::size_t column = 0; column < 3U; ++column) {
            result.basis[row][column] = 0.0;
            for (std::size_t k = 0; k < 3U; ++k) {
                result.basis[row][column] +=
                    parent.basis[row][k] * local.basis[k][column];
            }
        }
    }
    result.translation = apply(parent, local.translation);
    return result;
}

double determinant(const Transform& t) {
    const auto& m = t.basis;
    return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
           m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
           m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
}

bool finite(const colgen::Vec3d& v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

std::string non_finite_frame_message(std::size_t index, const Frame& frame) {
    static constexpr const char* component_names[] = {
        "right.x", "right.y", "right.z",
        "up.x", "up.y", "up.z",
        "at.x", "at.y", "at.z",
        "position.x", "position.y", "position.z"
    };
    const std::uint32_t component = frame.first_non_finite_component;
    const char* component_name = component < 12U ? component_names[component] : "unknown";
    std::ostringstream message;
    message << "Atomic FrameList transform is non-finite at frame " << index
            << ", component " << component_name << ", raw=0x"
            << std::uppercase << std::hex << std::setw(8) << std::setfill('0')
            << frame.first_non_finite_bits << ".";
    return message.str();
}

bool build_world_transform(std::size_t index, const std::vector<Frame>& frames,
                           std::vector<Transform>& world, std::vector<std::uint8_t>& state) {
    if (index >= frames.size()) return false;
    if (state[index] == 2U) return true;
    if (state[index] == 1U) return false;
    state[index] = 1U;
    const Transform local = local_transform(frames[index]);
    const std::int32_t parent = frames[index].parent_index;
    if (parent < -1 || (parent >= 0 && static_cast<std::size_t>(parent) >= frames.size())) {
        return false;
    }
    if (parent < 0) {
        world[index] = local;
    } else {
        const auto parent_index = static_cast<std::size_t>(parent);
        if (!build_world_transform(parent_index, frames, world, state)) return false;
        world[index] = compose(world[parent_index], local);
    }
    const double det = determinant(world[index]);
    if (!std::isfinite(det) || std::fabs(det) <= 1e-12) return false;
    for (const auto& row : world[index].basis) {
        for (double value : row) if (!std::isfinite(value)) return false;
    }
    if (!finite(world[index].translation)) return false;
    state[index] = 2U;
    return true;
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

const Chunk* find_child(const Chunk& parent, std::uint32_t type) {
    for (const Chunk& child : parent.children) {
        if (child.type == type) return &child;
    }
    return nullptr;
}

}  // namespace

DffCollisionPipelineResult generate_col_from_dff(
    std::span<const std::uint8_t> bytes,
    const std::string& model_name,
    std::uint16_t model_id) {
    if (model_name.empty()) return failure("Nama model tidak boleh kosong.");
    const ParseResult parsed = parse_dff_chunks(bytes);
    if (!parsed.ok()) {
        return failure(std::string("DFF chunk parsing gagal: ") + to_string(parsed.error) +
                       " — " + parsed.message);
    }
    const Chunk* clump = nullptr;
    for (const Chunk& root : parsed.roots) {
        if (root.type == kClump) clump = &root;
    }
    if (clump == nullptr) return failure("DFF tidak memiliki CLUMP yang valid.");

    const DocumentResult decoded = decode_dff_document(*clump, bytes);
    if (!decoded.ok()) {
        return failure(std::string("DFF document decoding gagal: ") +
                       to_string(decoded.error) + " — " + decoded.message);
    }
    const DffDocument& document = decoded.document;
    if (document.frames.empty() || document.geometries.empty() || document.atomics.empty()) {
        return failure("DFF tidak memiliki FrameList, GeometryList, atau Atomic yang dapat diproses.");
    }

    const Chunk* geometry_list = find_child(*clump, kGeometryList);
    if (geometry_list == nullptr) return failure("GeometryList chunk tidak ditemukan.");
    std::vector<const Chunk*> geometry_chunks;
    for (const Chunk& child : geometry_list->children) {
        if (child.type == kGeometry) geometry_chunks.push_back(&child);
    }
    if (geometry_chunks.size() != document.geometries.size()) {
        return failure("Jumlah Geometry chunk tidak konsisten dengan document model.");
    }
    for (std::size_t i = 0; i < geometry_chunks.size(); ++i) {
        if (has_skin_plugin(*geometry_chunks[i])) {
            return failure("DFF mengandung Skin plugin. Skinned geometry belum didukung dan tidak akan diproses sebagai static mesh.");
        }
        const GeometryDocument& geometry = document.geometries[i];
        if (geometry.data.native_geometry ||
            geometry.geometry_error == ParseError::UnsupportedNativeGeometry) {
            return failure("DFF menggunakan native geometry OGL/PS2/Xbox yang belum didukung.");
        }
        if (geometry.geometry_error != ParseError::None) {
            return failure("Geometry STRUCT/BinMesh tidak lolos validasi.");
        }
    }

    // Only frames used by collision Atomics (and their parent chains) need a
    // usable world transform. Light/camera attachment frames are retained and
    // structurally validated by the document decoder, but do not participate
    // in collision geometry and must not block an otherwise valid static mesh.
    std::vector<Transform> world(document.frames.size());
    std::vector<std::uint8_t> transform_state(document.frames.size(), 0U);
    for (const Atomic& atomic : document.atomics) {
        if (atomic.frame_index >= document.frames.size()) {
            return failure("Atomic frame index is outside FrameList.");
        }
        std::size_t current = atomic.frame_index;
        while (true) {
            const Frame& frame = document.frames[current];
            if (!frame.transform_finite) {
                return failure(non_finite_frame_message(current, frame));
            }
            if (frame.parent_index < 0) break;
            current = static_cast<std::size_t>(frame.parent_index);
        }
        if (!build_world_transform(atomic.frame_index, document.frames, world, transform_state)) {
            return failure("Atomic FrameList world transform is singular or numerically invalid at frame " +
                           std::to_string(atomic.frame_index) + ".");
        }
    }

    colgen::CanonicalGeometry canonical;
    canonical.model_name = model_name;
    canonical.geometry_kind = colgen::GeometryKind::StandardGeometry;
    canonical.validation_status = colgen::ValidationStatus::Valid;
    canonical.validation_level = colgen::ValidationLevel::L1_BinaryIntegrity;
    canonical.traceability.source_name = model_name;
    canonical.traceability.chunk_offset = static_cast<std::uint32_t>(
        std::min<std::size_t>(clump->header_offset, std::numeric_limits<std::uint32_t>::max()));
    canonical.traceability.decision_note =
        "Decoded non-native RenderWare STRUCT/BinMesh; Atomic FrameList world transforms applied.";

    std::size_t expanded_vertices = 0U;
    std::size_t expanded_triangles = 0U;
    for (std::size_t atomic_index = 0; atomic_index < document.atomics.size(); ++atomic_index) {
        const Atomic& atomic = document.atomics[atomic_index];
        if (atomic.geometry_index >= document.geometries.size() ||
            atomic.frame_index >= world.size()) {
            return failure("Atomic merujuk Geometry atau Frame di luar batas.");
        }
        const GeometryDocument& geometry = document.geometries[atomic.geometry_index];
        const GeometryData& data = geometry.data;
        if (data.morph_targets.size() != 1U || !data.morph_targets[0].has_positions ||
            data.morph_targets[0].positions_xyz.size() !=
                static_cast<std::size_t>(data.vertex_count) * 3U) {
            return failure("Geometry harus memiliki tepat satu morph target dengan posisi vertex lengkap.");
        }

        const bool use_bin_mesh = data.has_bin_mesh && data.bin_mesh_indices_present;
        const std::vector<MeshTriangle>& source_triangles =
            use_bin_mesh ? data.bin_mesh_triangles : data.struct_triangles;
        const std::vector<MaterialBinding>& material_bindings =
            use_bin_mesh ? geometry.bin_mesh_triangle_material_bindings
                         : geometry.struct_triangle_material_bindings;
        if (source_triangles.empty()) return failure("Geometry tidak memiliki triangle topology yang dapat digunakan.");
        if (material_bindings.size() != source_triangles.size()) {
            return failure("Material binding tidak sejajar dengan triangle topology.");
        }
        if (expanded_vertices > kMaxExpandedVertices - data.vertex_count ||
            expanded_triangles > kMaxExpandedTriangles - source_triangles.size()) {
            return failure("DFF gabungan melewati batas vertex/triangle pipeline.");
        }

        const std::uint32_t vertex_base = static_cast<std::uint32_t>(canonical.vertices.size());
        const Transform& transform = world[atomic.frame_index];
        const bool mirrored = determinant(transform) < 0.0;
        const auto& positions = data.morph_targets[0].positions_xyz;
        for (std::size_t i = 0; i < positions.size(); i += 3U) {
            const colgen::Vec3d local{
                positions[i], positions[i + 1U], positions[i + 2U]
            };
            const colgen::Vec3d transformed = apply(transform, local);
            if (!finite(transformed)) return failure("Transform menghasilkan koordinat vertex non-finite.");
            canonical.vertices.push_back(transformed);
        }

        for (std::size_t triangle_index = 0; triangle_index < source_triangles.size(); ++triangle_index) {
            const MeshTriangle& source = source_triangles[triangle_index];
            if (source.indices[0] >= data.vertex_count ||
                source.indices[1] >= data.vertex_count ||
                source.indices[2] >= data.vertex_count) {
                return failure("Triangle mengandung indeks vertex di luar batas.");
            }
            const std::uint32_t material_definition =
                material_bindings[triangle_index].material_definition;
            if (material_definition > 255U) {
                return failure("Material definition melebihi rentang surface byte COL (0–255).");
            }
            std::uint32_t i0 = vertex_base + source.indices[0];
            std::uint32_t i1 = vertex_base + source.indices[1];
            std::uint32_t i2 = vertex_base + source.indices[2];
            if (mirrored) std::swap(i1, i2);
            canonical.triangles.push_back({i0, i1, i2});
            canonical.triangle_material_indices.push_back(material_definition);
            canonical.triangle_component_ids.push_back(static_cast<std::uint32_t>(atomic_index));
        }
        expanded_vertices += data.vertex_count;
        expanded_triangles += source_triangles.size();
    }

    if (canonical.vertices.empty() || canonical.triangles.empty()) {
        return failure("DFF tidak menghasilkan indexed triangle mesh.");
    }
    if (canonical.vertices.size() > std::numeric_limits<std::uint32_t>::max()) {
        return failure("Jumlah vertex melampaui batas indeks 32-bit.");
    }

    const auto reconstruction = colgen::geom::reconstruct_geometry(canonical);
    if (!reconstruction.reconstructed_ok) {
        return failure("Geometry reconstruction gagal: " +
                       (reconstruction.diagnostics.errors.empty()
                            ? std::string("mesh tidak valid.")
                            : reconstruction.diagnostics.errors.front().technical_cause));
    }
    if (reconstruction.invalid_index_triangle_count != 0U ||
        reconstruction.degenerate_triangle_count != 0U ||
        reconstruction.zero_area_triangle_count != 0U) {
        return failure("DFF memiliki triangle invalid/degenerate/zero-area; pipeline menolak penghapusan triangle secara diam-diam.");
    }

    colgen::col_geom::BasicCollisionConfig config;
    config.target_format = colgen::ColTargetFormat::Col3;
    config.model_id = model_id;
    config.allow_box_primitives = true;
    config.allow_sphere_primitives = true;
    config.allow_mesh_faces = true;
    config.allow_experimental_col4 = false;

    const auto generated = colgen::col_geom::generate_basic_collision(
        reconstruction.geometry, config);
    if (!generated.ok || !generated.serialized.ok || generated.serialized.bytes.empty()) {
        const std::string cause = generated.diagnostics.errors.empty()
            ? "Collision generation atau COL serialization gagal."
            : generated.diagnostics.errors.front().technical_cause;
        return failure(cause);
    }
    const auto readback = colgen::col::read_col_buffer(
        generated.serialized.bytes.data(), generated.serialized.bytes.size());
    if (!readback.ok || readback.model.format != colgen::ColTargetFormat::Col3) {
        return failure("COL3 read-back validation gagal.");
    }

    DffCollisionPipelineResult result;
    result.ok = true;
    result.input_vertices = static_cast<std::uint32_t>(expanded_vertices);
    result.input_triangles = static_cast<std::uint32_t>(expanded_triangles);
    result.geometry_count = static_cast<std::uint32_t>(document.geometries.size());
    result.atomic_count = static_cast<std::uint32_t>(document.atomics.size());
    result.generated_spheres = generated.generated_spheres;
    result.generated_boxes = generated.generated_boxes;
    result.generated_faces = generated.generated_faces;
    result.validation_level = static_cast<std::uint32_t>(generated.diagnostics.level);
    result.validation_status = static_cast<std::uint32_t>(generated.diagnostics.status);
    result.col_bytes = generated.serialized.bytes;
    return result;
}

}  // namespace colgen::dff
