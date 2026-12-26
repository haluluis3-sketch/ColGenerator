#pragma once

#include "colgen/canonical_geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace colgen::geometry {

enum class CoordinateSpace : std::uint8_t {
    Unknown = 0,
    RenderWareGeometryLocal,
    ModelLocal,
    GtaWorld,
    CollisionLocal
};

enum class TransformState : std::uint8_t {
    Unresolved = 0,
    Resolved,
    Applied,
    MirroredApplied
};

enum class OperationKind : std::uint8_t {
    Import = 0,
    Transform,
    CoordinateNormalization,
    Validation,
    Repair,
    Classification,
    Optimization,
    CollisionBuild
};

struct SourceDescriptor {
    std::string source_name;
    std::string source_content_sha256;
    std::uint64_t source_byte_size = 0;
    std::uint32_t rw_version = 0;
};

class SourceGeometry final {
public:
    SourceGeometry(const SourceGeometry&) = default;
    SourceGeometry(SourceGeometry&&) = delete;
    SourceGeometry& operator=(const SourceGeometry&) = delete;
    SourceGeometry& operator=(SourceGeometry&&) = delete;

    [[nodiscard]] const CanonicalGeometry& geometry() const noexcept { return *geometry_; }
    [[nodiscard]] const SourceDescriptor& descriptor() const noexcept { return descriptor_; }
    [[nodiscard]] const std::string& source_id() const noexcept { return source_id_; }
    [[nodiscard]] const std::string& content_fingerprint() const noexcept { return content_fingerprint_; }

private:
    SourceGeometry(std::shared_ptr<const CanonicalGeometry> geometry,
                   SourceDescriptor descriptor,
                   std::string source_id,
                   std::string content_fingerprint);

    std::shared_ptr<const CanonicalGeometry> geometry_;
    SourceDescriptor descriptor_;
    std::string source_id_;
    std::string content_fingerprint_;

    friend SourceGeometry make_source_geometry(CanonicalGeometry, SourceDescriptor);
};

struct OperationRecord {
    std::string operation_id;
    OperationKind kind = OperationKind::Validation;
    std::string operation_name;
    std::string parameters_json;
    std::string input_fingerprint;
    std::string output_fingerprint;
    std::string revision_before;
    std::string revision_after;
    ValidationStatus validation_status = ValidationStatus::Unsupported;
    ValidationLevel validation_level = ValidationLevel::L1_BinaryIntegrity;
    CoordinateSpace coordinate_space_before = CoordinateSpace::Unknown;
    TransformState transform_state_before = TransformState::Unresolved;
    CoordinateSpace coordinate_space_after = CoordinateSpace::Unknown;
    TransformState transform_state_after = TransformState::Unresolved;
};

struct WorkingGeometry {
    CanonicalGeometry geometry;
    std::string source_id;
    std::string revision_id;
    std::string content_fingerprint;
    CoordinateSpace coordinate_space = CoordinateSpace::Unknown;
    TransformState transform_state = TransformState::Unresolved;
    std::vector<OperationRecord> operation_history;
    DiagnosticLog latest_validation;
};

struct CollisionGeometry {
    CanonicalGeometry geometry;
    std::string source_id;
    std::string working_revision_id;
    std::string content_fingerprint;
    ValidationStatus validation_status = ValidationStatus::Unsupported;
    ValidationLevel validation_level = ValidationLevel::L1_BinaryIntegrity;
    CoordinateSpace coordinate_space = CoordinateSpace::Unknown;
    TransformState transform_state = TransformState::Unresolved;
    std::vector<OperationRecord> operation_history;
};

[[nodiscard]] std::string compute_sha256_hex(const std::uint8_t* data, std::size_t size);\n[[nodiscard]] std::string compute_geometry_fingerprint(const CanonicalGeometry& geometry);
[[nodiscard]] SourceGeometry make_source_geometry(CanonicalGeometry geometry,
                                                   SourceDescriptor descriptor);
[[nodiscard]] WorkingGeometry make_working_geometry(
    const SourceGeometry& source,
    CoordinateSpace coordinate_space = CoordinateSpace::RenderWareGeometryLocal);

// parameters_json must be a deterministic JSON object supplied by the operation; key ordering and numeric formatting are caller-canonicalized.
[[nodiscard]] bool append_operation(
    WorkingGeometry& working,
    OperationKind kind,
    const std::string& operation_name,
    const std::string& parameters_json,
    CanonicalGeometry output_geometry,
    const DiagnosticLog& validation,
    std::string* error = nullptr,
    std::optional<CoordinateSpace> coordinate_space_after = std::nullopt,
    std::optional<TransformState> transform_state_after = std::nullopt
);

[[nodiscard]] std::optional<CollisionGeometry> make_collision_geometry(
    const WorkingGeometry& working,
    ValidationStatus validation_status,
    ValidationLevel validation_level
);

}  // namespace colgen::geometry
