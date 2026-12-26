#include "colgen/geometry_lifecycle.hpp"

#include <bit>
#include <cstdio>
#include <utility>

namespace colgen::geometry {
namespace {

constexpr std::uint64_t kFnvOffset = 14695981039346656037ULL;
constexpr std::uint64_t kFnvPrime = 1099511628211ULL;

void hash_byte(std::uint64_t& hash, std::uint8_t value) {
    hash = (hash ^ value) * kFnvPrime;
}

template <typename UInt>
void hash_unsigned(std::uint64_t& hash, UInt value) {
    std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (std::size_t i = 0; i < sizeof(UInt); ++i) {
        hash_byte(hash, static_cast<std::uint8_t>(bits & 0xffu));
        bits >>= 8u;
    }
}

void hash_string(std::uint64_t& hash, const std::string& value) {
    hash_unsigned(hash, static_cast<std::uint64_t>(value.size()));
    for (const unsigned char byte : value) hash_byte(hash, byte);
}

void hash_double(std::uint64_t& hash, double value) {
    hash_unsigned(hash, std::bit_cast<std::uint64_t>(value));
}

void hash_vec3(std::uint64_t& hash, const Vec3d& value) {
    hash_double(hash, value.x);
    hash_double(hash, value.y);
    hash_double(hash, value.z);
}

std::string hex64(std::uint64_t value) {
    char buffer[17]{};
    std::snprintf(buffer, sizeof(buffer), "%016llx",
                  static_cast<unsigned long long>(value));
    return buffer;
}

std::string revision_id(std::uint64_t revision, const std::string& fingerprint) {
    char prefix[24]{};
    std::snprintf(prefix, sizeof(prefix), "rev-%08llx-",
                  static_cast<unsigned long long>(revision));
    return std::string(prefix) + fingerprint;
}

}  // namespace

SourceGeometry::SourceGeometry(std::shared_ptr<const CanonicalGeometry> geometry,
                               SourceDescriptor descriptor,
                               std::string source_id,
                               std::string content_fingerprint)
    : geometry_(std::move(geometry)),
      descriptor_(std::move(descriptor)),
      source_id_(std::move(source_id)),
      content_fingerprint_(std::move(content_fingerprint)) {}

std::string compute_geometry_fingerprint(const CanonicalGeometry& geometry) {
    std::uint64_t hash = kFnvOffset;
    hash_string(hash, geometry.model_name);
    hash_unsigned(hash, static_cast<std::uint8_t>(geometry.geometry_kind));
    hash_unsigned(hash, static_cast<std::uint8_t>(geometry.validation_status));
    hash_unsigned(hash, static_cast<std::uint8_t>(geometry.validation_level));

    hash_unsigned(hash, static_cast<std::uint64_t>(geometry.vertices.size()));
    for (const auto& vertex : geometry.vertices) hash_vec3(hash, vertex);

    hash_unsigned(hash, static_cast<std::uint64_t>(geometry.normals.size()));
    for (const auto& normal : geometry.normals) hash_vec3(hash, normal);

    hash_unsigned(hash, static_cast<std::uint64_t>(geometry.triangles.size()));
    for (std::size_t i = 0; i < geometry.triangles.size(); ++i) {
        const auto& triangle = geometry.triangles[i];
        hash_unsigned(hash, triangle.i0);
        hash_unsigned(hash, triangle.i1);
        hash_unsigned(hash, triangle.i2);
        hash_unsigned(hash, i < geometry.triangle_material_indices.size()
                                ? geometry.triangle_material_indices[i] : 0u);
        hash_unsigned(hash, i < geometry.triangle_component_ids.size()
                                ? geometry.triangle_component_ids[i] : 0u);
    }

    hash_unsigned(hash, static_cast<std::uint64_t>(geometry.frames.size()));
    for (const auto& frame : geometry.frames) {
        hash_unsigned(hash, static_cast<std::uint32_t>(frame.frame_id));
        hash_unsigned(hash, static_cast<std::uint32_t>(frame.parent_frame_id));
        hash_string(hash, frame.name);
        for (double value : frame.local_transform.m) hash_double(hash, value);
        for (double value : frame.world_transform.m) hash_double(hash, value);
        hash_unsigned(hash, static_cast<std::uint8_t>(frame.negative_determinant));
    }

    hash_unsigned(hash, static_cast<std::uint64_t>(geometry.atomics.size()));
    for (const auto& atomic : geometry.atomics) {
        hash_unsigned(hash, atomic.atomic_index);
        hash_unsigned(hash, static_cast<std::uint32_t>(atomic.frame_id));
        hash_unsigned(hash, atomic.geometry_index);
    }

    hash_unsigned(hash, static_cast<std::uint64_t>(geometry.materials.size()));
    for (const auto& material : geometry.materials) {
        hash_unsigned(hash, material.material_index);
        hash_string(hash, material.texture_name);
        hash_unsigned(hash, static_cast<std::uint8_t>(material.has_alpha));
    }

    hash_string(hash, geometry.traceability.source_name);
    hash_unsigned(hash, geometry.traceability.rw_version);
    hash_unsigned(hash, geometry.traceability.chunk_offset);
    hash_string(hash, geometry.traceability.decision_note);
    return hex64(hash);
}

SourceGeometry make_source_geometry(CanonicalGeometry geometry, SourceDescriptor descriptor) {
    const std::string fingerprint = compute_geometry_fingerprint(geometry);
    const std::string source_id = "src-" + fingerprint;
    auto immutable = std::make_shared<const CanonicalGeometry>(std::move(geometry));
    return SourceGeometry(std::move(immutable), std::move(descriptor), source_id, fingerprint);
}

WorkingGeometry make_working_geometry(const SourceGeometry& source,
                                      CoordinateSpace coordinate_space) {
    WorkingGeometry working{};
    working.geometry = source.geometry();
    working.source_id = source.source_id();
    working.content_fingerprint = compute_geometry_fingerprint(working.geometry);
    working.revision_id = revision_id(0, working.content_fingerprint);
    working.coordinate_space = coordinate_space;
    working.transform_state = TransformState::Unresolved;
    working.latest_validation.status = working.geometry.validation_status;
    working.latest_validation.level = working.geometry.validation_level;
    return working;
}

bool append_operation(WorkingGeometry& working,
                      OperationKind kind,
                      const std::string& operation_name,
                      const std::string& parameters_json,
                      CanonicalGeometry output_geometry,
                      const DiagnosticLog& validation,
                      std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) *error = message;
        return false;
    };
    if (operation_name.empty()) return fail("Operation name must not be empty");
    if (parameters_json.empty() || parameters_json.front() != '{' ||
        parameters_json.back() != '}') {
        return fail("Operation parameters must be a canonical JSON object");
    }
    if (working.source_id.empty() || working.revision_id.empty() ||
        working.content_fingerprint.empty()) {
        return fail("Working geometry provenance is incomplete");
    }

    const std::string output_fingerprint = compute_geometry_fingerprint(output_geometry);
    const std::uint64_t sequence = static_cast<std::uint64_t>(working.operation_history.size()) + 1u;
    std::uint64_t operation_hash = kFnvOffset;
    hash_string(operation_hash, working.source_id);
    hash_unsigned(operation_hash, sequence);
    hash_string(operation_hash, operation_name);
    hash_string(operation_hash, parameters_json);
    hash_string(operation_hash, working.content_fingerprint);
    hash_string(operation_hash, output_fingerprint);

    OperationRecord record{};
    record.operation_id = "op-" + hex64(operation_hash);
    record.kind = kind;
    record.operation_name = operation_name;
    record.parameters_json = parameters_json;
    record.input_fingerprint = working.content_fingerprint;
    record.output_fingerprint = output_fingerprint;
    record.revision_before = working.revision_id;
    record.revision_after = revision_id(sequence, output_fingerprint);
    record.validation_status = validation.status;
    record.validation_level = validation.level;

    working.geometry = std::move(output_geometry);
    working.content_fingerprint = output_fingerprint;
    working.revision_id = record.revision_after;
    working.latest_validation = validation;
    working.operation_history.push_back(std::move(record));
    if (error != nullptr) error->clear();
    return true;
}

std::optional<CollisionGeometry> make_collision_geometry(
    const WorkingGeometry& working,
    ValidationStatus validation_status,
    ValidationLevel validation_level) {
    if (working.source_id.empty() || working.revision_id.empty() ||
        working.content_fingerprint.empty() || working.geometry.vertices.empty() ||
        working.geometry.triangles.empty() ||
        validation_status == ValidationStatus::Invalid ||
        validation_status == ValidationStatus::Unsupported) {
        return std::nullopt;
    }

    CollisionGeometry collision{};
    collision.geometry = working.geometry;
    collision.source_id = working.source_id;
    collision.working_revision_id = working.revision_id;
    collision.content_fingerprint = working.content_fingerprint;
    collision.validation_status = validation_status;
    collision.validation_level = validation_level;
    return collision;
}

}  // namespace colgen::geometry
