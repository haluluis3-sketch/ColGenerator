#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "colgen/canonical_geometry.hpp"
#include "colgen/col_codec.hpp"
#include "colgen/structural_analysis.hpp"
#include "colgen/status_and_error.hpp"
#include "colgen/surface_classification.hpp"
#include "colgen/types.hpp"

namespace colgen::col_geom {

struct BasicCollisionConfig {
    ColTargetFormat target_format = ColTargetFormat::Col3;
    std::uint16_t model_id = 0;
    bool allow_box_primitives = true;
    bool allow_sphere_primitives = true;
    bool allow_mesh_faces = true;
    double box_volume_fill_min = 0.72;
    double sphere_aspect_ratio_max = 1.25;
    double max_quantization_error_eq = 0.02;
    bool allow_experimental_col4 = false;
    SurfaceClassificationConfig surface_classification{};
};

struct BasicCollisionResult {
    bool ok = false;
    col::ColModel col_model{};
    col::ColWriteResult serialized{};
    spatial::StructuralAnalysisResult structural_analysis{};
    spatial::NegativeSpaceValidationResult structural_validation{};
    DiagnosticLog diagnostics{};
    std::uint32_t generated_spheres = 0;
    std::uint32_t generated_boxes = 0;
    std::uint32_t generated_faces = 0;
};

BasicCollisionResult generate_basic_collision(
    const CanonicalGeometry& reconstructed_geometry,
    const BasicCollisionConfig& config = {}
);

}  // namespace colgen::col_geom
