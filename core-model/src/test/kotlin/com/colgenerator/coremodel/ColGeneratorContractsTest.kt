package com.colgenerator.coremodel

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class ColGeneratorContractsTest {

    @Test
    fun `default config targets COL3 and Auto Balanced`() {
        val config = GenerationConfig()
        assertEquals(ColTargetFormat.COL3, config.targetFormat)
        assertEquals(GenerationProfile.AUTO_BALANCED, config.profile)
        assertTrue(config.preserveNegativeSpace)
        assertTrue(config.enforceStrictDeterminism)
    }

    @Test
    fun `diagnostic report flags blocking errors and statuses`() {
        val report = DiagnosticReport(
            status = ValidationStatus.INVALID,
            reachedLevel = ValidationLevel.L1_BINARY_INTEGRITY,
            errors = listOf(
                EngineError(
                    errorId = "ERR_DFF_001",
                    subsystem = "01. DFF Intelligence Engine",
                    technicalCause = "Chunk size exceeds remaining buffer length",
                    severity = ErrorSeverity.ERROR,
                    recoveryRecommendation = "Verify DFF file integrity before importing"
                )
            )
        )
        assertTrue(report.hasBlockingErrors())
    }

    @Test
    fun `valid with warnings report does not flag blocking error`() {
        val report = DiagnosticReport(
            status = ValidationStatus.VALID_WITH_WARNINGS,
            reachedLevel = ValidationLevel.L2_GEOMETRIC_INTEGRITY,
            geometricFacts = listOf(GeometricFact("planar_floor", "Horizontal dominant face")),
            functionalInferences = listOf(
                FunctionalInference("Likely floor surface", 0.72, "Planar horizontal geometry")
            )
        )
        assertFalse(report.hasBlockingErrors())
    }
}