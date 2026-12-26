#include "colgen/dff/dff_collision_pipeline.hpp"

#include "colgen/basic_collision_generator.hpp"
#include "colgen/dff/dff_chunk_parser.hpp"
#include "colgen/dff/dff_geometry_intake.hpp"
#include "colgen/geometry_reconstruction.hpp"
#include "colgen/geometry_lifecycle.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <locale>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

namespace colgen::dff {
namespace {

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

std::string diagnostic_failure_message(const colgen::DiagnosticLog& diagnostics,
                                       const std::string& fallback) {
    const auto actionable = std::find_if(
        diagnostics.errors.begin(), diagnostics.errors.end(),
        [](const colgen::EngineError& item) {
            return item.severity == colgen::ErrorSeverity::Error ||
                   item.severity == colgen::ErrorSeverity::Critical;
        });
    if (actionable == diagnostics.errors.end()) return fallback;

    std::ostringstream message;
    message << actionable->error_id << " [" << actionable->subsystem << "]: "
            << actionable->technical_cause;
    if (!actionable->recovery_recommendation.empty()) {
        message << " Recovery: " << actionable->recovery_recommendation;
    }
    return message.str();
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

Transform local_transform(const colgen::FrameNode& frame) {
    Transform result;
    result.basis[0][0] = frame.local_transform.m[0];
    result.basis[0][1] = frame.local_transform.m[1];
    result.basis[0][2] = frame.local_transform.m[2];
    result.basis[1][0] = frame.local_transform.m[4];
    result.basis[1][1] = frame.local_transform.m[5];
    result.basis[1][2] = frame.local_transform.m[6];
    result.basis[2][0] = frame.local_transform.m[8];
    result.basis[2][1] = frame.local_transform.m[9];
    result.basis[2][2] = frame.local_transform.m[10];
    result.translation = {
        frame.local_transform.m[12],
        frame.local_transform.m[13],
        frame.local_transform.m[14]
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

colgen::Vec3d apply_normal(const Transform& transform, const colgen::Vec3d& normal) {
    // Inverse-transpose of the linear transform, followed by normalization.
    const double det = determinant(transform);
    if (!std::isfinite(det) || std::fabs(det) <= 1e-12) return {};
    const auto& m = transform.basis;
    const double inv_det = 1.0 / det;
    const double inv[3][3] = {
        {(m[1][1]*m[2][2]-m[1][2]*m[2][1])*inv_det,
         (m[0][2]*m[2][1]-m[0][1]*m[2][2])*inv_det,
         (m[0][1]*m[1][2]-m[0][2]*m[1][1])*inv_det},
        {(m[1][2]*m[2][0]-m[1][0]*m[2][2])*inv_det,
         (m[0][0]*m[2][2]-m[0][2]*m[2][0])*inv_det,
         (m[0][2]*m[1][0]-m[0][0]*m[1][2])*inv_det},
        {(m[1][0]*m[2][1]-m[1][1]*m[2][0])*inv_det,
         (m[0][1]*m[2][0]-m[0][0]*m[2][1])*inv_det,
         (m[0][0]*m[1][1]-m[0][1]*m[1][0])*inv_det}
    };
    const colgen::Vec3d transformed{
        inv[0][0]*normal.x + inv[1][0]*normal.y + inv[2][0]*normal.z,
        inv[0][1]*normal.x + inv[1][1]*normal.y + inv[2][1]*normal.z,
        inv[0][2]*normal.x + inv[1][2]*normal.y + inv[2][2]*normal.z
    };
    const double magnitude = std::sqrt(
        transformed.x*transformed.x + transformed.y*transformed.y + transformed.z*transformed.z);
    if (!std::isfinite(magnitude) || magnitude <= 1e-15) return {};
    return {transformed.x/magnitude, transformed.y/magnitude, transformed.z/magnitude};
}

std::string non_finite_frame_message(std::size_t index, const colgen::FrameNode& frame) {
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

bool build_world_transform(std::size_t index, const std::vector<colgen::FrameNode>& frames,
                           std::vector<Transform>& world, std::vector<std::uint8_t>& state) {
    if (index >= frames.size()) return false;
    if (state[index] == 2U) return true;
    if (state[index] == 1U) return false;
    state[index] = 1U;
    const Transform local = local_transform(frames[index]);
    const std::int32_t parent = frames[index].parent_frame_id;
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

}  // namespace

DffCollisionPipelineResult generate_col_from_dff(
    std::span<const std::uint8_t> bytes,
    const std::string& model_name,
    std::uint16_t model_id,
    const colgen::SurfaceClassificationConfig& surface_classification) {
    if (model_name.empty()) return failure("Nama model tidak boleh kosong.");
    const DffGeometryIntakeResult intake = intake_dff_geometry(bytes, model_name);
    if (!intake.ok || intake.source == nullptr) {
        return failure(std::string("DFF Geometry Intake gagal: ") + intake.error);
    }
    const colgen::CanonicalGeometry& source_geometry = intake.source->geometry();
    const std::vector<colgen::FrameNode>& frames = source_geometry.frames;
    const std::vector<colgen::AtomicRef>& atomics = source_geometry.atomics;
    if (frames.empty() || intake.geometry_count == 0U || atomics.empty() ||
        source_geometry.geometries.size() != intake.geometry_count ||
        source_geometry.atomics.size() != atomics.size()) {
        return failure("M1 SourceGeometry tidak konsisten dengan identitas DFF hasil decoding.");
    }

    // Only frames used by collision Atomics (and their parent chains) need a
    // usable world transform. Light/camera attachment frames are retained and
    // structurally validated by the document decoder, but do not participate
    // in collision geometry and must not block an otherwise valid static mesh.
    std::vector<Transform> world(frames.size());
    std::vector<std::uint8_t> transform_state(frames.size(), 0U);
    for (const colgen::AtomicRef& atomic : atomics) {
        if (atomic.frame_id < 0 || static_cast<std::size_t>(atomic.frame_id) >= frames.size()) {
            return failure("Atomic frame index is outside FrameList.");
        }
        const std::size_t atomic_frame_index = static_cast<std::size_t>(atomic.frame_id);
        std::size_t current = atomic_frame_index;
        while (true) {
            const colgen::FrameNode& frame = frames[current];
            if (!frame.source_transform_finite) {
                return failure(non_finite_frame_message(current, frame));
            }
            if (frame.parent_frame_id < 0) break;
            current = static_cast<std::size_t>(frame.parent_frame_id);
        }
        if (!build_world_transform(atomic_frame_index, frames, world, transform_state)) {
            return failure("Atomic FrameList world transform is singular or numerically invalid at frame " +
                           std::to_string(atomic_frame_index) + ".");
        }
    }

    colgen::CanonicalGeometry canonical;
    canonical.model_name = model_name;
    canonical.geometry_kind = colgen::GeometryKind::StandardGeometry;
    canonical.object_category = surface_classification.object_category;
    canonical.validation_status = colgen::ValidationStatus::Valid;
    canonical.validation_level = colgen::ValidationLevel::L1_BinaryIntegrity;
    canonical.traceability = source_geometry.traceability;
    canonical.traceability.decision_note =
        "M1 immutable DFF SourceGeometry intake; Atomic FrameList world transforms applied once during collision preparation. "
        "RenderWare material identity is retained separately from GTA physical surface IDs. "
        "Explicit per-material overrides take priority; high-signal source texture names may be used for conservative surface inference. "
        "Object category remains descriptive metadata, and ambiguous/unmapped textures use the configured fallback surface.";

    const bool any_geometries_have_normals = std::any_of(
        source_geometry.geometries.begin(), source_geometry.geometries.end(),
        [](const colgen::GeometryRef& ref) { return ref.has_normals; });
    const bool any_geometries_have_colors = std::any_of(
        source_geometry.geometries.begin(), source_geometry.geometries.end(),
        [](const colgen::GeometryRef& ref) { return ref.has_vertex_colors; });
    const std::uint8_t uv_set_count = std::accumulate(
        source_geometry.geometries.begin(), source_geometry.geometries.end(),
        static_cast<std::uint8_t>(0U),
        [](std::uint8_t count, const colgen::GeometryRef& ref) {
            return std::max(count, ref.uv_set_count);
        });
    // SourceGeometry remains immutable and records exactly which Geometry
    // owns each optional attribute. The transformed collision working set
    // uses neutral placeholders only to keep its global per-vertex arrays
    // aligned when different source Geometries expose different layouts.
    canonical.uv_sets.resize(uv_set_count);
    std::size_t expanded_vertices = 0U;
    std::size_t expanded_triangles = 0U;
    for (std::size_t atomic_index = 0; atomic_index < atomics.size(); ++atomic_index) {
        const colgen::AtomicRef& atomic = atomics[atomic_index];
        if (atomic.atomic_index != atomic_index || atomic.geometry_index >= intake.geometry_count ||
            atomic.frame_id < 0 || static_cast<std::size_t>(atomic.frame_id) >= world.size()) {
            return failure("Atomic merujuk Geometry atau Frame di luar batas atau memiliki identitas tidak konsisten.");
        }
        const std::size_t atomic_frame_index = static_cast<std::size_t>(atomic.frame_id);
        const colgen::GeometryRef& source_ref = source_geometry.geometries[atomic.geometry_index];
        const std::size_t source_vertex_count = source_ref.vertex_count;
        const std::size_t source_triangle_count = source_ref.triangle_count;
        if (source_ref.first_vertex > source_geometry.vertices.size() ||
            source_vertex_count > source_geometry.vertices.size() - source_ref.first_vertex ||
            source_ref.first_triangle > source_geometry.triangles.size() ||
            source_triangle_count > source_geometry.triangles.size() - source_ref.first_triangle ||
            source_ref.first_triangle > source_geometry.triangle_material_indices.size() ||
            source_triangle_count > source_geometry.triangle_material_indices.size() - source_ref.first_triangle ||
            source_ref.first_triangle > source_geometry.triangle_material_local_definitions.size() ||
            source_triangle_count > source_geometry.triangle_material_local_definitions.size() -
                                        source_ref.first_triangle ||
            source_ref.first_material > source_geometry.materials.size() ||
            source_ref.material_count > source_geometry.materials.size() - source_ref.first_material) {
            return failure("M1 GeometryRef range is outside immutable SourceGeometry arrays.");
        }
        if (source_triangle_count == 0U) {
            return failure("M1 SourceGeometry contains no triangle topology for this Geometry.");
        }
        if (expanded_vertices > kMaxExpandedVertices - source_vertex_count ||
            expanded_triangles > kMaxExpandedTriangles - source_triangle_count) {
            return failure("DFF gabungan melewati batas vertex/triangle pipeline.");
        }

        const std::uint32_t vertex_base = static_cast<std::uint32_t>(canonical.vertices.size());
        const Transform& transform = world[atomic_frame_index];
        const bool mirrored = determinant(transform) < 0.0;
        if (source_ref.has_normals &&
            (source_ref.first_vertex > source_geometry.normals.size() ||
             source_vertex_count > source_geometry.normals.size() - source_ref.first_vertex)) {
            return failure("GeometryRef normal range is outside immutable SourceGeometry arrays.");
        }
        if (source_ref.first_uv_set > source_geometry.uv_sets.size() ||
            source_ref.uv_set_count > source_geometry.uv_sets.size() - source_ref.first_uv_set) {
            return failure("GeometryRef UV-set range is outside immutable SourceGeometry arrays.");
        }
        if (source_ref.has_vertex_colors &&
            (source_ref.first_color_byte > source_geometry.vertex_colors_rgba.size() ||
             source_ref.color_byte_count > source_geometry.vertex_colors_rgba.size() - source_ref.first_color_byte ||
             source_ref.color_byte_count != source_vertex_count * 4U)) {
            return failure("GeometryRef prelight-color range is outside immutable SourceGeometry arrays.");
        }
        for (std::size_t set_index = 0; set_index < uv_set_count; ++set_index) {
            auto& destination_uv = canonical.uv_sets[set_index];
            if (set_index < source_ref.uv_set_count) {
                const auto& source_uv = source_geometry.uv_sets[source_ref.first_uv_set + set_index];
                if (source_uv.size() != source_vertex_count * 2U) {
                    return failure("DFF UV set length does not match its Geometry vertex count.");
                }
                destination_uv.insert(destination_uv.end(), source_uv.begin(), source_uv.end());
            } else {
                // Preserve vertex/set alignment without claiming these are
                // source UV coordinates; the original per-Geometry UV count
                // remains available in the immutable SourceGeometry snapshot.
                destination_uv.insert(destination_uv.end(), source_vertex_count * 2U, 0.0F);
            }
        }
        for (std::size_t vertex_index = 0; vertex_index < source_vertex_count; ++vertex_index) {
            const colgen::Vec3d transformed = apply(
                transform, source_geometry.vertices[source_ref.first_vertex + vertex_index]);
            if (!finite(transformed)) return failure("Transform menghasilkan koordinat vertex non-finite.");
            canonical.vertices.push_back(transformed);
            if (any_geometries_have_normals) {
                if (source_ref.has_normals) {
                    const auto transformed_normal = apply_normal(
                        transform, source_geometry.normals[source_ref.first_vertex + vertex_index]);
                    if (!finite(transformed_normal)) return failure("Normal transform menghasilkan nilai non-finite.");
                    canonical.normals.push_back(transformed_normal);
                } else {
                    canonical.normals.push_back({});
                }
            }
            if (any_geometries_have_colors) {
                if (source_ref.has_vertex_colors) {
                    const std::size_t color_offset = source_ref.first_color_byte + vertex_index * 4U;
                    for (std::size_t channel = 0; channel < 4U; ++channel) {
                        canonical.vertex_colors_rgba.push_back(
                            source_geometry.vertex_colors_rgba[color_offset + channel]);
                    }
                } else {
                    // Opaque white is the neutral prelight multiplier for a
                    // Geometry with no source color array.
                    canonical.vertex_colors_rgba.insert(
                        canonical.vertex_colors_rgba.end(), 4U, 255U);
                }
            }
        }

        for (std::size_t triangle_index = 0; triangle_index < source_triangle_count; ++triangle_index) {
            const colgen::TriangleIndices& source =
                source_geometry.triangles[source_ref.first_triangle + triangle_index];
            if (source.i0 < source_ref.first_vertex || source.i0 >= source_ref.first_vertex + source_vertex_count ||
                source.i1 < source_ref.first_vertex || source.i1 >= source_ref.first_vertex + source_vertex_count ||
                source.i2 < source_ref.first_vertex || source.i2 >= source_ref.first_vertex + source_vertex_count) {
                return failure("M1 SourceGeometry triangle references a vertex outside its Geometry range.");
            }
            const std::uint32_t source_material_identity =
                source_geometry.triangle_material_indices[source_ref.first_triangle + triangle_index];
            const std::uint32_t material_definition =
                source_geometry.triangle_material_local_definitions[source_ref.first_triangle + triangle_index];
            if (source_material_identity >= source_geometry.materials.size() ||
                material_definition >= source_ref.material_count) {
                return failure("DFF triangle material reference is outside the source Geometry material-definition range.");
            }
            std::uint32_t i0 = vertex_base + (source.i0 - source_ref.first_vertex);
            std::uint32_t i1 = vertex_base + (source.i1 - source_ref.first_vertex);
            std::uint32_t i2 = vertex_base + (source.i2 - source_ref.first_vertex);
            if (mirrored) std::swap(i1, i2);
            canonical.triangles.push_back({i0, i1, i2});
            // Preserve the source-wide RenderWare material identity. The collision
            // generator resolves it through explicit user overrides, never by ordinal.
            canonical.triangle_material_indices.push_back(source_material_identity);
            canonical.triangle_component_ids.push_back(static_cast<std::uint32_t>(atomic_index));
        }
        expanded_vertices += source_vertex_count;
        expanded_triangles += source_triangle_count;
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
            diagnostic_failure_message(reconstruction.diagnostics, "mesh tidak valid."));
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
    config.surface_classification = surface_classification;

    auto canonical_overrides = config.surface_classification.material_overrides;
    std::sort(canonical_overrides.begin(), canonical_overrides.end(),
        [](const auto& left, const auto& right) {
            return left.renderware_material_index < right.renderware_material_index;
        });
    std::ostringstream config_json_stream;
    config_json_stream.imbue(std::locale::classic());
    const std::string model_name_sha256 = colgen::geometry::compute_sha256_hex(
        reinterpret_cast<const std::uint8_t*>(model_name.data()), model_name.size());
    config_json_stream << std::setprecision(17)
        << "{"
        << "\"allow_box_primitives\":" << (config.allow_box_primitives ? "true" : "false") << ','
        << "\"allow_experimental_col4\":" << (config.allow_experimental_col4 ? "true" : "false") << ','
        << "\"allow_mesh_faces\":" << (config.allow_mesh_faces ? "true" : "false") << ','
        << "\"allow_sphere_primitives\":" << (config.allow_sphere_primitives ? "true" : "false") << ','
        << "\"box_volume_fill_min\":" << config.box_volume_fill_min << ','
        << "\"default_surface\":" << static_cast<unsigned int>(config.surface_classification.default_surface) << ','
        << "\"infer_from_texture_names\":" << (config.surface_classification.infer_from_texture_names ? "true" : "false") << ','
        << "\"max_quantization_error_eq\":" << config.max_quantization_error_eq << ','
        << "\"model_id\":" << config.model_id << ','
        << "\"model_name_sha256\":\"" << model_name_sha256 << "\","
        << "\"object_category\":" << static_cast<unsigned int>(config.surface_classification.object_category) << ','
        << "\"overrides\":[";
    for (std::size_t i = 0; i < canonical_overrides.size(); ++i) {
        if (i) config_json_stream << ',';
        config_json_stream << "{\"physical_surface\":"
            << static_cast<unsigned int>(canonical_overrides[i].physical_surface)
            << ",\"renderware_material_index\":"
            << canonical_overrides[i].renderware_material_index << '}';
    }
    config_json_stream << "],"
        << "\"sphere_aspect_ratio_max\":" << config.sphere_aspect_ratio_max << ','
        << "\"target_format\":" << static_cast<unsigned int>(config.target_format)
        << '}';
    const std::string processing_config_json = config_json_stream.str();
    const std::string processing_config_sha256 = colgen::geometry::compute_sha256_hex(
        reinterpret_cast<const std::uint8_t*>(processing_config_json.data()),
        processing_config_json.size());

    const auto generated = colgen::col_geom::generate_basic_collision(
        reconstruction.geometry, config);
    if (!generated.ok || !generated.serialized.ok || generated.serialized.bytes.empty()) {
        return failure(diagnostic_failure_message(
            generated.diagnostics, "Collision generation atau COL serialization gagal."));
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
    result.geometry_count = intake.geometry_count;
    result.atomic_count = intake.atomic_count;
    result.generated_spheres = generated.generated_spheres;
    result.generated_boxes = generated.generated_boxes;
    result.generated_faces = generated.generated_faces;
    result.validation_level = static_cast<std::uint32_t>(generated.diagnostics.level);
    result.validation_status = static_cast<std::uint32_t>(generated.diagnostics.status);
    result.object_category = surface_classification.object_category;
    result.processing_config_json = processing_config_json;
    result.processing_config_sha256 = processing_config_sha256;
    result.col_bytes = generated.serialized.bytes;
    return result;
}

}  // namespace colgen::dff
