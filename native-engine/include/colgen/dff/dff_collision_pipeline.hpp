#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "colgen/surface_classification.hpp"

namespace colgen::dff {

struct DffCollisionPipelineResult {
    bool ok = false;
    std::string error;
    std::uint32_t input_vertices = 0;
    std::uint32_t input_triangles = 0;
    std::uint32_t geometry_count = 0;
    std::uint32_t atomic_count = 0;
    std::uint32_t generated_spheres = 0;
    std::uint32_t generated_boxes = 0;
    std::uint32_t generated_faces = 0;
    std::uint32_t validation_level = 0;
    std::uint32_t validation_status = 0;
    ObjectCategory object_category = ObjectCategory::Unknown;
    std::string processing_config_json;
    std::string processing_config_sha256;
    std::vector<std::uint8_t> col_bytes;
};

// Parses a complete DFF CLUMP, expands supported non-native static geometry
// through Atomic frame transforms, reconstructs the canonical mesh, generates
// conservative collision, and returns a read-back-validated COL3 buffer.
// Unsupported native/skinned/animated inputs fail closed.
[[nodiscard]] DffCollisionPipelineResult generate_col_from_dff(
    std::span<const std::uint8_t> bytes,
    const std::string& model_name,
    std::uint16_t model_id = 0,
    const SurfaceClassificationConfig& surface_classification = {}
);

}  // namespace colgen::dff
