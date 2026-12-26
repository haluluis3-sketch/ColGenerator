#include "colgen/dff/dff_collision_pipeline.hpp"
#include "colgen/dff/dff_geometry_intake.hpp"
#include "colgen/col_codec.hpp"
#include "colgen/geometry_lifecycle.hpp"
#include "verification_report_writer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

namespace {

constexpr const char* kFixtureId = "barrio3b_lae";
constexpr const char* kExpectedSha256 =
    "2f85548bf5cc02153fb1cb472963a1f8a67bb6cf22c49f1972a53d4136cd5396";
constexpr std::uint64_t kExpectedBytes = 83478U;

std::string json_escape(const std::string& value) {
    std::ostringstream out;
    for (const unsigned char ch : value) {
        switch (ch) {
            case '"': out << "\\\""; break;
            case '\\': out << "\\\\"; break;
            case '\n': out << "\\n"; break;
            case '\r': out << "\\r"; break;
            case '\t': out << "\\t"; break;
            default:
                if (ch < 0x20U) {
                    out << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<unsigned int>(ch) << std::dec;
                } else {
                    out << static_cast<char>(ch);
                }
        }
    }
    return out.str();
}

void emit_report(const std::string& status, const std::string& message,
                 const std::string& source_sha, std::uint64_t byte_size,
                 std::uint32_t geometries, std::uint32_t atomics,
                 std::size_t vertices, std::size_t triangles,
                 std::size_t splits, std::uint32_t generated_faces,
                 const std::string& col_sha, std::size_t readback_faces,
                 const std::string& processing_config_json = {},
                 const std::string& processing_config_sha256 = {}) {
    std::ostringstream out;
    out << "{\n"
        << "  \"schema\": \"colgen.verification.v1\",\n"
        << "  \"contract_version\": \"1.0.0\",\n"
        << "  \"fixture\": {\"id\": \"" << kFixtureId
        << "\", \"sha256\": \"" << source_sha
        << "\", \"byte_size\": " << byte_size << "},\n"
        << "  \"engine\": {\"language\": \"C++20\", \"commit\": \""
        << json_escape(std::getenv("GITHUB_SHA") ? std::getenv("GITHUB_SHA") : "local")
        << "\", \"run_id\": \""
        << json_escape(std::getenv("GITHUB_RUN_ID") ? std::getenv("GITHUB_RUN_ID") : "local")
        << "\", \"run_attempt\": \""
        << json_escape(std::getenv("GITHUB_RUN_ATTEMPT") ? std::getenv("GITHUB_RUN_ATTEMPT") : "local")
        << "\"},\n"
        << "  \"processing_config\": {\"canonical_json\": \""
        << json_escape(processing_config_json) << "\", \"sha256\": \""
        << processing_config_sha256 << "\"},\n"
        << "  \"stages\": {\n"
        << "    \"dff_intake\": {\"status\": \"" << status
        << "\", \"geometries\": " << geometries
        << ", \"atomics\": " << atomics
        << ", \"vertices\": " << vertices
        << ", \"binmesh_triangles\": " << triangles
        << ", \"binmesh_splits\": " << splits << "},\n"
        << "    \"col3_generation\": {\"status\": \"" << status
        << "\", \"faces\": " << generated_faces
        << ", \"sha256\": \"" << col_sha << "\"},\n"
        << "    \"col3_readback\": {\"status\": \"" << status
        << "\", \"faces\": " << readback_faces << "},\n"
        << "    \"independent_dff\": {\"status\": \"BLOCKED\"},\n"
        << "    \"independent_col3\": {\"status\": \"BLOCKED\"},\n"
        << "    \"android_runtime\": {\"status\": \"BLOCKED\"}\n"
        << "  },\n"
        << "  \"differences\": ";
    if (status == "FAIL") {
        out << "[{\"code\":\"DIFF_REAL_DFF_REGRESSION\","
            << "\"severity\":\"CRITICAL\",\"path\":\"$\","
            << "\"message\":\"" << json_escape(message) << "\"}]";
    } else {
        out << "[]";
    }
    const std::string gate_status = status == "PASS" ? "BLOCKED" : status;
    const std::string gate_message = status == "PASS"
        ? "C++ host stages passed; independent parser and Android runtime stages remain BLOCKED."
        : message;
    out << ",\n"
        << "  \"release_gate\": {\"status\": \"" << gate_status
        << "\", \"message\": \"" << json_escape(gate_message) << "\"}\n"
        << "}\n";
    const std::string report = out.str();
    const char* report_path = std::getenv("COLGEN_VERIFICATION_REPORT");
    if (report_path != nullptr && report_path[0] != '\0') {
        if (std::filesystem::exists(report_path)) {
            throw std::runtime_error("refusing to overwrite existing C++ verification report");
        }
        std::ofstream file(report_path, std::ios::binary);
        if (file) file << report;
    }
    std::cout << report;
}

bool close_to(double actual, double expected, double tolerance) {
    return std::isfinite(actual) && std::abs(actual - expected) <= tolerance;
}

}  // namespace

int main() {
    const char* fixture_path = std::getenv("COLGEN_REAL_DFF_FIXTURE");
    if (fixture_path == nullptr || fixture_path[0] == '\0') {
        std::cerr << "BLOCKED: set COLGEN_REAL_DFF_FIXTURE to the licensed barrio3b_lae.dff file.\n";
        emit_report("BLOCKED", "Real DFF binary is not present in this CI/runtime; the manifest alone is not executable fixture evidence.",
                    kExpectedSha256, kExpectedBytes, 0U, 0U, 0U, 0U, 0U, 0U, "", 0U);
        return 77;
    }

    const std::filesystem::path path(fixture_path);
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "FAIL: cannot open real DFF fixture: " << path.string() << '\n';
        return EXIT_FAILURE;
    }
    const std::vector<std::uint8_t> bytes(
        (std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>{});
    const std::string source_sha = colgen::geometry::compute_sha256_hex(bytes.data(), bytes.size());
    if (bytes.size() != kExpectedBytes || source_sha != kExpectedSha256) {
        emit_report("FAIL", "Fixture byte size or SHA-256 differs from the pinned manifest.",
                    source_sha, bytes.size(), 0U, 0U, 0U, 0U, 0U, 0U, "", 0U);
        return EXIT_FAILURE;
    }

    const auto intake = colgen::dff::intake_dff_geometry(bytes, path.filename().string());
    if (!intake.ok || !intake.source) {
        emit_report("FAIL", intake.error, source_sha, bytes.size(), 0U, 0U, 0U, 0U, 0U, 0U, "", 0U);
        return EXIT_FAILURE;
    }

    const auto& source = *intake.source;
    const auto& geometry = source.geometry();
    if (const char* canonical_path = std::getenv("COLGEN_DFF_CANONICAL_OUTPUT");
        canonical_path != nullptr && canonical_path[0] != '\0') {
        if (!colgen::test_verification::write_dff_canonical(
                canonical_path, source_sha, bytes.size(), geometry)) {
            emit_report("FAIL", "Unable to write canonical DFF projection.", source_sha,
                        bytes.size(), intake.geometry_count, intake.atomic_count,
                        geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                        geometry.bin_mesh_splits.size(), 0U, "", 0U);
            return EXIT_FAILURE;
        }
    }
    const std::array<std::uint32_t, 4> expected_plugin_ids{
        0x50eU, 39056125U, 39056121U, 39056120U
    };
    const std::array<std::uint32_t, 4> expected_plugin_sizes{
        20228U, 4U, 6732U, 204U
    };
    const std::array<std::uint64_t, 4> expected_plugin_offsets{
        56046U, 76286U, 76302U, 83046U
    };
    const std::array<const char*, 4> expected_plugin_sha256{
        "c28600da9d9fef44832d2a1680cb9f1a91359112b49a98a2726a1869e9e95c91",
        "df3f619804a92fdb4057192dc43dd748ea778adc52bc498ce80524c014b81119",
        "7e1fbfad41c3bd1b3e8a945e9adc74dfade42b5957acd988d7f76b4b8b871a5c",
        "281c8a589acd36d54a461f0704717051405c2ff90f6f6834e41307422627e6f1"
    };
    bool plugins_ok = geometry.source_plugins.size() == expected_plugin_ids.size();
    for (std::size_t i = 0; plugins_ok && i < expected_plugin_ids.size(); ++i) {
        const auto& plugin = geometry.source_plugins[i];
        plugins_ok = plugin.geometry_index == 0U &&
            plugin.plugin_id == expected_plugin_ids[i] &&
            plugin.source_chunk_offset == expected_plugin_offsets[i] &&
            plugin.payload_size == expected_plugin_sizes[i] &&
            plugin.payload_sha256 == expected_plugin_sha256[i];
    }
    const bool geometry_ok =
        plugins_ok &&
        intake.geometry_count == 1U &&
        intake.atomic_count == 1U &&
        geometry.geometries.size() == 1U &&
        geometry.atomics.size() == 1U &&
        geometry.vertices.size() == 1682U &&
        geometry.source_struct_triangles.size() == 1678U &&
        geometry.source_bin_mesh_triangles.size() == 1678U &&
        geometry.bin_mesh_splits.size() == 10U &&
        geometry.bin_mesh_indices.size() == 5034U &&
        geometry.geometries[0].source_chunk_offset == 358U &&
        geometry.geometries[0].has_bin_mesh &&
        geometry.geometries[0].bin_mesh_indices_present &&
        geometry.frames.size() == 3U &&
        geometry.atomics[0].frame_id == 0 &&
        geometry.frames[0].source_transform_finite;
    if (!geometry_ok) {
        emit_report("FAIL", "Decoded geometry, topology, plugin metadata, or Atomic transform differs from the fixture contract.",
                    source_sha, bytes.size(), intake.geometry_count, intake.atomic_count,
                    geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                    geometry.bin_mesh_splits.size(), 0U, "", 0U);
        return EXIT_FAILURE;
    }

    double min_x = geometry.vertices.front().x;
    double min_y = geometry.vertices.front().y;
    double min_z = geometry.vertices.front().z;
    double max_x = min_x, max_y = min_y, max_z = min_z;
    for (const auto& vertex : geometry.vertices) {
        if (!std::isfinite(vertex.x) || !std::isfinite(vertex.y) || !std::isfinite(vertex.z)) {
            emit_report("FAIL", "Source vertex contains a non-finite coordinate.",
                        source_sha, bytes.size(), intake.geometry_count, intake.atomic_count,
                        geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                        geometry.bin_mesh_splits.size(), 0U, "", 0U);
            return EXIT_FAILURE;
        }
        min_x = std::min(min_x, vertex.x); min_y = std::min(min_y, vertex.y);
        min_z = std::min(min_z, vertex.z); max_x = std::max(max_x, vertex.x);
        max_y = std::max(max_y, vertex.y); max_z = std::max(max_z, vertex.z);
    }
    const bool bounds_ok =
        close_to(min_x, -7.27024841, 1.0e-5) &&
        close_to(min_y, -4.30705261, 1.0e-5) &&
        close_to(min_z, -2.74939728, 1.0e-5) &&
        close_to(max_x, 7.28001404, 1.0e-5) &&
        close_to(max_y, 4.42291451, 1.0e-5) &&
        close_to(max_z, 2.75562382, 1.0e-5);
    if (!bounds_ok) {
        emit_report("FAIL", "Decoded source-space vertex bounds differ from the independently recorded fixture observations.",
                    source_sha, bytes.size(), intake.geometry_count, intake.atomic_count,
                    geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                    geometry.bin_mesh_splits.size(), 0U, "", 0U);
        return EXIT_FAILURE;
    }

    const auto generated = colgen::dff::generate_col_from_dff(bytes, "barrio3b_lae", 43U);
    if (!generated.ok || generated.col_bytes.empty()) {
        emit_report("FAIL", generated.error, source_sha, bytes.size(), intake.geometry_count,
                    intake.atomic_count, geometry.vertices.size(),
                    geometry.source_bin_mesh_triangles.size(), geometry.bin_mesh_splits.size(),
                    generated.generated_faces, "", 0U);
        return EXIT_FAILURE;
    }
    if (const char* col_path = std::getenv("COLGEN_COL3_OUTPUT");
        col_path != nullptr && col_path[0] != '\0') {
        if (std::filesystem::exists(col_path)) {
            throw std::runtime_error("refusing to overwrite existing generated COL3 artifact");
        }
        std::ofstream col_file(col_path, std::ios::binary);
        if (!col_file || !col_file.write(
                reinterpret_cast<const char*>(generated.col_bytes.data()),
                static_cast<std::streamsize>(generated.col_bytes.size()))) {
            emit_report("FAIL", "Unable to write generated COL3 bytes.", source_sha,
                        bytes.size(), intake.geometry_count, intake.atomic_count,
                        geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                        geometry.bin_mesh_splits.size(), generated.generated_faces, "", 0U);
            return EXIT_FAILURE;
        }
    }
    const std::string col_sha = colgen::geometry::compute_sha256_hex(
        generated.col_bytes.data(), generated.col_bytes.size());
    const auto readback = colgen::col::read_col_buffer(
        generated.col_bytes.data(), generated.col_bytes.size());
    if (!readback.ok || readback.model.format != colgen::ColTargetFormat::Col3 ||
        readback.model.faces.size() != generated.generated_faces) {
        emit_report("FAIL", "COL3 readback failed or face count differs from the generated result.",
                    source_sha, bytes.size(), intake.geometry_count, intake.atomic_count,
                    geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                    geometry.bin_mesh_splits.size(), generated.generated_faces, col_sha,
                    readback.model.faces.size());
        return EXIT_FAILURE;
    }

    if (const char* canonical_col_path = std::getenv("COLGEN_COL3_CANONICAL_OUTPUT");
        canonical_col_path != nullptr && canonical_col_path[0] != '\0') {
        if (!colgen::test_verification::write_col3_canonical(
                canonical_col_path, readback.model)) {
            emit_report("FAIL", "Unable to write canonical COL3 readback projection.", source_sha,
                        bytes.size(), intake.geometry_count, intake.atomic_count,
                        geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                        geometry.bin_mesh_splits.size(), generated.generated_faces, col_sha,
                        readback.model.faces.size());
            return EXIT_FAILURE;
        }
    }

    emit_report("PASS", "Pinned real DFF intake, source-space bounds, C++ COL3 generation, and COL3 readback passed.",
                source_sha, bytes.size(), intake.geometry_count, intake.atomic_count,
                geometry.vertices.size(), geometry.source_bin_mesh_triangles.size(),
                geometry.bin_mesh_splits.size(), generated.generated_faces, col_sha,
                readback.model.faces.size(), generated.processing_config_json,
                generated.processing_config_sha256);
    return EXIT_SUCCESS;
}
