#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace colgen {

enum class ValidationLevel : std::uint8_t {
    L1_BinaryIntegrity = 1,
    L2_GeometricIntegrity = 2,
    L3_StructuralPreservation = 3,
    L4_NumericalAccuracy = 4,
    L5_RuntimeCompatibility = 5
};

enum class ValidationStatus : std::uint8_t {
    Valid = 0,
    ValidWithWarnings,
    Invalid,
    Unsupported,
    EngineVerified
};

enum class ErrorSeverity : std::uint8_t {
    Info = 0,
    Warning,
    Error,
    Critical
};

struct EngineError {
    std::string error_id;
    std::string subsystem;
    std::string technical_cause;
    ErrorSeverity severity = ErrorSeverity::Error;
    std::string recovery_recommendation;
};

struct GeometricFact {
    std::string fact_id;
    std::string description;
};

struct FunctionalInference {
    std::string inference_id;
    double confidence = 0.0;
    std::string rationale;
};

struct DiagnosticLog {
    ValidationStatus status = ValidationStatus::Unsupported;
    ValidationLevel level = ValidationLevel::L1_BinaryIntegrity;
    std::vector<GeometricFact> facts;
    std::vector<FunctionalInference> inferences;
    std::vector<EngineError> errors;
};

}  // namespace colgen