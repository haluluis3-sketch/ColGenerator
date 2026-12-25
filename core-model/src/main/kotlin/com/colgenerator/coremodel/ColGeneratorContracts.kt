package com.colgenerator.coremodel

enum class ValidationLevel(val levelCode: String) {
    L1_BINARY_INTEGRITY("L1"),
    L2_GEOMETRIC_INTEGRITY("L2"),
    L3_STRUCTURAL_PRESERVATION("L3"),
    L4_NUMERICAL_ACCURACY("L4"),
    L5_RUNTIME_COMPATIBILITY("L5")
}

enum class ValidationStatus {
    VALID,
    VALID_WITH_WARNINGS,
    INVALID,
    UNSUPPORTED,
    ENGINE_VERIFIED
}

enum class GeometryKind {
    STANDARD_GEOMETRY,
    NATIVE_GEOMETRY,
    SKINNED_GEOMETRY,
    INCOMPLETE_GEOMETRY,
    UNSUPPORTED_GEOMETRY
}

enum class ColTargetFormat(val label: String, val experimental: Boolean = false) {
    COL2("COL2"),
    COL3("COL3"),
    COL4("COL4", experimental = true)
}

enum class GenerationProfile(val label: String) {
    AUTO_BALANCED("Auto Balanced"),
    HIGH_FIDELITY("High Fidelity"),
    PERFORMANCE("Performance"),
    STRUCTURAL("Structural"),
    SURFACE_ACCURATE("Surface Accurate"),
    CONSERVATIVE("Conservative")
}

enum class ErrorSeverity {
    INFO,
    WARNING,
    ERROR,
    CRITICAL
}

data class EngineError(
    val errorId: String,
    val subsystem: String,
    val technicalCause: String,
    val severity: ErrorSeverity,
    val recoveryRecommendation: String
)

data class GenerationConfig(
    val targetFormat: ColTargetFormat = ColTargetFormat.COL3,
    val profile: GenerationProfile = GenerationProfile.AUTO_BALANCED,
    val maxMemoryBudgetBytes: Long = 128L * 1024L * 1024L,
    val preserveNegativeSpace: Boolean = true,
    val enforceStrictDeterminism: Boolean = true
)

data class GeometricFact(
    val key: String,
    val value: String
)

data class FunctionalInference(
    val label: String,
    val confidence: Double,
    val rationale: String
)

data class DiagnosticReport(
    val status: ValidationStatus,
    val reachedLevel: ValidationLevel,
    val geometricFacts: List<GeometricFact> = emptyList(),
    val functionalInferences: List<FunctionalInference> = emptyList(),
    val errors: List<EngineError> = emptyList(),
    val outputSha256: String? = null
) {
    fun hasBlockingErrors(): Boolean =
        errors.any { it.severity == ErrorSeverity.ERROR || it.severity == ErrorSeverity.CRITICAL } ||
            status == ValidationStatus.INVALID ||
            status == ValidationStatus.UNSUPPORTED
}