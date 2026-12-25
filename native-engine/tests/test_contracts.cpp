#include <cassert>
#include <cmath>
#include <limits>
#include <string>

#include "colgen/canonical_geometry.hpp"
#include "colgen/status_and_error.hpp"
#include "colgen/types.hpp"

namespace {

void test_identity_matrix_and_default_contract() {
    colgen::Mat4d identity{};
    assert(std::fabs(identity.m[0] - 1.0) < 1e-12);
    assert(std::fabs(identity.m[5] - 1.0) < 1e-12);
    assert(std::fabs(identity.m[10] - 1.0) < 1e-12);
    assert(std::fabs(identity.m[15] - 1.0) < 1e-12);

    colgen::CanonicalGeometry geom;
    assert(geom.geometry_kind == colgen::GeometryKind::IncompleteGeometry);
    assert(geom.validation_status == colgen::ValidationStatus::Unsupported);
    assert(geom.validation_level == colgen::ValidationLevel::L1_BinaryIntegrity);
    assert(geom.vertices.empty());
    assert(geom.triangles.empty());
}

void test_error_and_inference_separation() {
    colgen::EngineError err;
    err.error_id = "ERR_M1_001";
    err.subsystem = "01. DFF Intelligence Engine";
    err.technical_cause = "Unverified binary layout";
    err.severity = colgen::ErrorSeverity::Error;
    err.recovery_recommendation = "Validate format specification before parsing";

    colgen::GeometricFact fact{"planar_surface", "Coplanar vertex set detected"};
    colgen::FunctionalInference inf{"candidate_floor", 0.50, "Unverified functional role"};

    assert(err.error_id == "ERR_M1_001");
    assert(fact.fact_id == "planar_surface");
    assert(inf.confidence >= 0.0 && inf.confidence <= 1.0);
}

void test_overflow_guard_arithmetic() {
    const std::size_t a = std::numeric_limits<std::size_t>::max() - 4;
    const std::size_t b = 10;
    const bool would_overflow = (b > std::numeric_limits<std::size_t>::max() - a);
    assert(would_overflow);
}

}  // namespace

int main() {
    test_identity_matrix_and_default_contract();
    test_error_and_inference_separation();
    test_overflow_guard_arithmetic();
    return 0;
}