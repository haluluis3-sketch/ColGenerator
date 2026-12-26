#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>
#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

namespace colgen::col {
inline constexpr double COL_VERTEX_QUANT_SCALE = 128.0;
inline constexpr double COL_VERTEX_QUANT_MIN = -256.0;
inline constexpr double COL_VERTEX_QUANT_MAX = 32767.0 / 128.0;

struct ColSurface { std::uint8_t material=0, flag=0, brightness=0, light=0; };
struct ColSphere { Vec3f center{}; float radius=0.0f; ColSurface surface{}; };
struct ColBox { Vec3f min{}, max{}; ColSurface surface{}; };
struct ColFace { std::uint16_t a=0,b=0,c=0; ColSurface surface{}; };
struct ColModel {
    std::string model_name;
    std::uint16_t model_id=0;
    ColTargetFormat format=ColTargetFormat::Col3;
    // Legacy FileHeader bit preserved as metadata; SA's loader forces the
    // corresponding runtime collision-data flag to false.
    bool uses_disks=false;
    Vec3f bounds_min{}, bounds_max{}, bounds_center{};
    float bounds_radius=0.0f;
    std::vector<ColSphere> spheres;
    std::vector<ColBox> boxes;
    std::vector<Vec3d> vertices;
    std::vector<ColFace> faces;
    std::vector<Vec3d> shadow_vertices;
    std::vector<ColFace> shadow_faces;
};
struct QuantizationReport {
    bool within_range=false, within_tolerance=false;
    double max_error_eq=0.0, allowed_error_eq=0.02;
    std::size_t overflow_vertex_count=0;
};
struct FaceQuantizationReport {
    bool topology_preserved=false;
    std::size_t source_degenerate_face_count=0;
    std::size_t quantized_degenerate_face_count=0;
    std::size_t flipped_face_count=0;
    std::size_t invalid_face_count=0;
    // SIZE_MAX means that no face of the corresponding class was observed.
    std::size_t first_source_degenerate_face_index=static_cast<std::size_t>(-1);
    std::size_t first_quantized_degenerate_face_index=static_cast<std::size_t>(-1);
    std::size_t first_flipped_face_index=static_cast<std::size_t>(-1);
    std::size_t first_invalid_face_index=static_cast<std::size_t>(-1);
    double minimum_quantized_area=0.0;
    double maximum_normal_deviation_degrees=0.0;
};

struct ColWriteConfig {
    ColTargetFormat target_format=ColTargetFormat::Col3;
    double max_quantization_error_eq=0.02;
    bool allow_experimental_col4=false;
    bool run_readback_validation=true;
};
struct ColWriteResult {
    bool ok=false;
    std::vector<std::uint8_t> bytes;
    QuantizationReport quantization{};
    FaceQuantizationReport face_quantization{};
    FaceQuantizationReport shadow_face_quantization{};
    DiagnosticLog diagnostics{};
};
struct ColReadResult {
    bool ok=false;
    ColModel model{};
    DiagnosticLog diagnostics{};
};
QuantizationReport evaluate_vertex_quantization(const std::vector<Vec3d>& vertices,double allowed_error_eq);
FaceQuantizationReport evaluate_face_quantization(
    const std::vector<Vec3d>& vertices, const std::vector<ColFace>& faces);
ColWriteResult write_col_model(const ColModel& model,const ColWriteConfig& config={});
ColReadResult read_col_buffer(const std::uint8_t* data,std::size_t size);
} // namespace colgen::col
