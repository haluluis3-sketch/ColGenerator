package com.colgenerator.app

import android.os.Build
import android.util.Log
import androidx.test.platform.app.InstrumentationRegistry
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileNotFoundException
import java.security.MessageDigest
import androidx.lifecycle.Lifecycle
import androidx.test.core.app.ActivityScenario
import androidx.test.ext.junit.runners.AndroidJUnit4
import com.colgenerator.nativebridge.NativeEngineBridge
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class NativeEngineBridgeInstrumentedTest {

    @Test
    fun unifiedVerificationContractProducesAndroidLaneReport() {
        val instrumentation = InstrumentationRegistry.getInstrumentation()
        val context = instrumentation.targetContext
        val testAssets = instrumentation.context.assets
        val hostReport = testAssets.open("host-verification.json").bufferedReader().use {
            JSONObject(it.readText())
        }
        val hostFixture = JSONObject(hostReport.getJSONObject("fixture").toString())
        val hostEngine = hostReport.getJSONObject("engine")
        val hostStages = hostReport.getJSONObject("stages")
        val differences = JSONArray(hostReport.optJSONArray("differences")?.toString() ?: "[]")
        val commit = BuildConfig.COLGEN_GIT_SHA
        val abi = Build.SUPPORTED_ABIS.firstOrNull() ?: "unknown"
        val contractVersion = NativeEngineBridge.getContractVersion()

        var runtimeStatus = "PASS"
        var runtimeMessage = "JNI library loaded and native contract responded."
        if (commit.isBlank() || commit == "local" || commit != hostEngine.optString("commit")) {
            runtimeStatus = "FAIL"
            runtimeMessage = "Android and host reports do not identify the same source commit."
            differences.put(
                JSONObject()
                    .put("code", "DIFF_ANDROID_COMMIT_PARITY")
                    .put("severity", "CRITICAL")
                    .put("path", "$.engine.commit")
                    .put("message", runtimeMessage)
                    .put("cpp_value", hostEngine.optString("commit"))
                    .put("reference_value", commit)
            )
        }
        if (NativeEngineBridge.ensureLoaded().isFailure ||
            contractVersion != "colgen-contract-v0.2.0"
        ) {
            runtimeStatus = "FAIL"
            runtimeMessage = "Android JNI load or native contract version verification failed."
            differences.put(
                JSONObject()
                    .put("code", "DIFF_ANDROID_NATIVE_RUNTIME")
                    .put("severity", "CRITICAL")
                    .put("path", "$.stages.android_runtime")
                    .put("message", runtimeMessage)
                    .put("cpp_value", "colgen-contract-v0.2.0")
                    .put("reference_value", contractVersion)
            )
        }

        var dffParityStatus = "BLOCKED"
        var dffParityMessage = "Real DFF fixture was not attached to the Android instrumentation assets."
        try {
            val fixtureBytes = testAssets.open("barrio3b_lae.dff").use { it.readBytes() }
            val fixtureSha = sha256Hex(fixtureBytes)
            if (fixtureSha != hostFixture.getString("sha256") ||
                fixtureBytes.size.toLong() != hostFixture.getLong("byte_size")
            ) {
                throw IllegalStateException("Android and host did not receive identical DFF bytes.")
            }
            val generated = NativeEngineBridge.processDff(
                payload = fixtureBytes,
                modelName = "barrio3b_lae",
                modelId = 43
            ).getOrThrow()
            val hostIntake = hostStages.getJSONObject("dff_intake")
            val hostGeneration = hostStages.getJSONObject("col3_generation")
            val generatedSha = sha256Hex(generated.colBytes)
            val matches =
                generated.inputVertexCount == hostIntake.getInt("vertices") &&
                generated.inputTriangleCount == hostIntake.getInt("binmesh_triangles") &&
                generated.geometryCount == hostIntake.getInt("geometries") &&
                generated.atomicCount == hostIntake.getInt("atomics") &&
                generated.generatedFaces == hostGeneration.getInt("faces") &&
                generatedSha == hostGeneration.getString("sha256")
            if (!matches) {
                throw IllegalStateException("Android DFF pipeline output differs from the host C++ baseline.")
            }
            dffParityStatus = "PASS"
            dffParityMessage = "Android processed the identical DFF bytes and reproduced host COL3 output."
        } catch (_: FileNotFoundException) {
            // No licensed real fixture was supplied to this workflow run.
        } catch (error: Exception) {
            dffParityStatus = "FAIL"
            dffParityMessage = error.message ?: error.javaClass.simpleName
            differences.put(
                JSONObject()
                    .put("code", "DIFF_ANDROID_DFF_PARITY")
                    .put("severity", "CRITICAL")
                    .put("path", "$.stages.android_dff_parity")
                    .put("message", dffParityMessage)
                    .put("cpp_value", "host C++ output")
                    .put("reference_value", dffParityMessage)
            )
        }

        val stages = JSONObject(hostStages.toString())
            .put(
                "android_runtime",
                JSONObject()
                    .put("status", runtimeStatus)
                    .put("abi", abi)
                    .put("device", Build.MODEL)
                    .put("contract_version", contractVersion)
                    .put("message", runtimeMessage)
            )
            .put(
                "android_dff_parity",
                JSONObject()
                    .put("status", dffParityStatus)
                    .put("message", dffParityMessage)
            )
        val engine = JSONObject(hostEngine.toString())
            .put("commit", commit)
            .put("abi", abi)
            .put("device", Build.MODEL)
        val report = JSONObject()
            .put("schema", "colgen.verification.v1")
            .put("fixture", hostFixture)
            .put("engine", engine)
            .put("stages", stages)
            .put("differences", differences)
            .apply {
                val executionId = hostReport.optString("execution_id")
                if (executionId.isNotBlank()) put("execution_id", executionId)
                hostReport.optJSONObject("provenance")?.let {
                    put("provenance", JSONObject(it.toString()))
                }
            }
            .put(
                "release_gate",
                JSONObject()
                    .put("status", "BLOCKED")
                    .put("message", "Final release gate is evaluated after host and Android reports are merged.")
            )
        File(context.filesDir, "colgen-android-verification.json").writeText(report.toString(2))
        Log.i("COLGEN_VERIFICATION", report.toString())
        assertEquals("PASS", runtimeStatus)
        assertTrue("Android real-DFF parity failed: $dffParityMessage", dffParityStatus != "FAIL")
    }

    private fun sha256Hex(bytes: ByteArray): String =
        MessageDigest.getInstance("SHA-256").digest(bytes).joinToString("") { "%02x".format(it) }

    @Test
    fun nativeCallFlowReturnsDataVerifiedByKotlin() {
        assertTrue(NativeEngineBridge.ensureLoaded().isSuccess)
        assertEquals("colgen-contract-v0.2.0", NativeEngineBridge.getContractVersion())
        val payload = byteArrayOf(
            0x00,
            0x01,
            0x7F,
            0x80.toByte(),
            0xFF.toByte()
        )
        val summary = NativeEngineBridge.inspectPayload(payload).getOrThrow()

        assertEquals(payload.size, summary.byteCount)
        assertEquals(fnv1a32(payload), summary.checksumFnv1a32)
        assertEquals(0, summary.firstByteUnsigned)
        assertEquals(255, summary.lastByteUnsigned)
    }

    @Test
    fun dffPipelineJniEntryPointRejectsMalformedInputWithDiagnostic() {
        assertTrue(NativeEngineBridge.ensureLoaded().isSuccess)

        val result = NativeEngineBridge.processDff(
            payload = byteArrayOf(0x00, 0x01, 0x02),
            modelName = "malformed-dff-fixture",
            modelId = 7
        )

        assertTrue(result.isFailure)
        assertTrue(result.exceptionOrNull() is IllegalArgumentException)
        assertTrue(result.exceptionOrNull()?.message.orEmpty().isNotBlank())
    }

    @Test
    fun nativeGeometryOperationReconstructsMeshAndDetectsProtectedOpening() {
        val result = NativeEngineBridge.analyzeGeometry(
            modelName = "android-doorway-fixture",
            verticesXyz = doorwayVertices,
            triangleIndices = doorwayTriangles
        ).getOrThrow()

        assertEquals(8, result.inputVertexCount)
        assertEquals(8, result.inputTriangleCount)
        assertEquals(8, result.validTriangleCount)
        assertEquals(0, result.invalidIndexTriangleCount)
        assertEquals(0, result.degenerateTriangleCount)
        assertEquals(1, result.connectedComponentCount)
        assertEquals(1, result.protectedOpeningCount)
        assertTrue(result.structuralAnalysisOk)
        assertNotNull(result.bounds)
        assertEquals(-0.5, result.bounds!!.minX, 1e-9)
        assertEquals(1.5, result.bounds!!.maxX, 1e-9)
        assertEquals(2.6, result.bounds!!.maxZ, 1e-9)
        assertNotNull(result.minOpeningClearance)
        assertTrue(result.minOpeningClearance!! > 0.9)
        assertTrue(result.minOpeningClearance!! < 1.1)
    }

    @Test
    fun geometryContractRejectsMalformedArraysAndNegativeIndices() {
        assertTrue(
            NativeEngineBridge.analyzeGeometry("bad-shape", doubleArrayOf(0.0, 1.0), intArrayOf())
                .exceptionOrNull() is IllegalArgumentException
        )
        assertTrue(
            NativeEngineBridge.analyzeGeometry(
                "negative-index",
                doubleArrayOf(0.0, 0.0, 0.0),
                intArrayOf(-1, 0, 0)
            ).exceptionOrNull() is IllegalArgumentException
        )
    }

    @Test
    fun geometryEngineReportsOutOfRangeIndicesWithoutFabricatingGeometry() {
        val result = NativeEngineBridge.analyzeGeometry(
            "invalid-index-fixture",
            doubleArrayOf(0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0),
            intArrayOf(0, 1, 99)
        ).getOrThrow()

        assertEquals(1, result.invalidIndexTriangleCount)
        assertEquals(0, result.validTriangleCount)
        assertFalse(result.structuralAnalysisOk)
        assertEquals(0, result.protectedOpeningCount)
    }

    @Test
    fun emptyNullAndLargePayloadsHaveDefinedBehavior() {
        val emptySummary = NativeEngineBridge.inspectPayload(byteArrayOf()).getOrThrow()
        assertEquals(0, emptySummary.byteCount)
        assertEquals(2_166_136_261L, emptySummary.checksumFnv1a32)
        assertNull(emptySummary.firstByteUnsigned)
        assertNull(emptySummary.lastByteUnsigned)

        val nullResult = NativeEngineBridge.inspectPayload(null)
        assertTrue(nullResult.isFailure)
        assertTrue(nullResult.exceptionOrNull() is IllegalArgumentException)

        val largePayload = ByteArray(256 * 1024) { index -> (index and 0xFF).toByte() }
        val largeSummary = NativeEngineBridge.inspectPayload(largePayload).getOrThrow()
        assertEquals(largePayload.size, largeSummary.byteCount)
        assertEquals(fnv1a32(largePayload), largeSummary.checksumFnv1a32)
        assertEquals(0, largeSummary.firstByteUnsigned)
        assertEquals(255, largeSummary.lastByteUnsigned)
    }

    @Test
    fun nativeBoundaryHandlesNullAndRejectsInvalidJvmArgumentTypes() {
        assertTrue(NativeEngineBridge.ensureLoaded().isSuccess)

        val payloadMethod = NativeEngineBridge::class.java.getDeclaredMethod(
            "nativeInspectPayload",
            ByteArray::class.java
        )
        payloadMethod.isAccessible = true
        assertNull("The JNI entry point must safely reject a null byte array.", payloadMethod.invoke(NativeEngineBridge, null))

        val geometryMethod = NativeEngineBridge::class.java.getDeclaredMethod(
            "nativeAnalyzeGeometry",
            String::class.java,
            DoubleArray::class.java,
            IntArray::class.java
        )
        geometryMethod.isAccessible = true
        try {
            geometryMethod.invoke(NativeEngineBridge, "null-arrays", null, intArrayOf())
            throw AssertionError("JNI geometry boundary must reject null arrays.")
        } catch (error: java.lang.reflect.InvocationTargetException) {
            assertTrue(error.cause is IllegalArgumentException)
        }
        try {
            geometryMethod.invoke(
                NativeEngineBridge,
                "negative-native-index",
                doubleArrayOf(0.0, 0.0, 0.0),
                intArrayOf(-1, 0, 0)
            )
            throw AssertionError("JNI must reject negative triangle indices.")
        } catch (error: java.lang.reflect.InvocationTargetException) {
            assertTrue(error.cause is IllegalArgumentException)
        }

        var rejected = false
        try {
            payloadMethod.invoke(NativeEngineBridge, "not-a-byte-array")
        } catch (_: IllegalArgumentException) {
            rejected = true
        }

        assertTrue("The JVM must reject an argument that does not match the byte[] JNI signature.", rejected)
    }

    @Test
    fun concurrentNativeCallsRemainConsistent() {
        val executor = Executors.newFixedThreadPool(6)
        try {
            val tasks = (0 until 24).map { index ->
                Callable {
                    val payload = ByteArray(1024) { offset -> ((offset + index) and 0xFF).toByte() }
                    val summary = NativeEngineBridge.inspectPayload(payload).getOrThrow()
                    val geometry = NativeEngineBridge.analyzeGeometry(
                        "concurrent-doorway-$index",
                        doorwayVertices,
                        doorwayTriangles
                    ).getOrThrow()
                    summary.byteCount == payload.size &&
                        summary.checksumFnv1a32 == fnv1a32(payload) &&
                        geometry.structuralAnalysisOk &&
                        geometry.protectedOpeningCount == 1 &&
                        NativeEngineBridge.getContractVersion() == "colgen-contract-v0.2.0"
                }
            }

            executor.invokeAll(tasks).forEach { future ->
                assertTrue("Concurrent JNI operation returned inconsistent data.", future.get())
            }
        } finally {
            executor.shutdownNow()
        }
    }

    @Test
    fun bridgeRemainsUsableAcrossActivityLifecycleAndRecreation() {
        assertTrue(NativeEngineBridge.ensureLoaded().isSuccess)

        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            scenario.onActivity {
                assertNotNull(NativeEngineBridge.getContractVersion())
                assertTrue(NativeEngineBridge.inspectPayload(byteArrayOf(4, 5, 6)).isSuccess)
            }

            scenario.moveToState(Lifecycle.State.CREATED)
            scenario.moveToState(Lifecycle.State.RESUMED)
            scenario.recreate()

            scenario.onActivity {
                assertEquals("colgen-contract-v0.2.0", NativeEngineBridge.getContractVersion())
                assertTrue(NativeEngineBridge.inspectPayload(byteArrayOf(9, 8, 7)).isSuccess)
            }
        }
    }


    private val doorwayVertices = doubleArrayOf(
        -0.5, 0.0, 0.0,  1.5, 0.0, 0.0,
         1.5, 0.0, 2.6, -0.5, 0.0, 2.6,
         0.0, 0.0, 0.2,  1.0, 0.0, 0.2,
         1.0, 0.0, 2.2,  0.0, 0.0, 2.2
    )

    private val doorwayTriangles = intArrayOf(
        0, 1, 5,  0, 5, 4,
        1, 2, 6,  1, 6, 5,
        2, 3, 7,  2, 7, 6,
        3, 0, 4,  3, 4, 7
    )

    private fun fnv1a32(bytes: ByteArray): Long {
        var checksum = 2_166_136_261L
        for (byte in bytes) {
            checksum = ((checksum xor (byte.toInt() and 0xFF).toLong()) * 16_777_619L) and 0xFFFF_FFFFL
        }
        return checksum
    }
}
