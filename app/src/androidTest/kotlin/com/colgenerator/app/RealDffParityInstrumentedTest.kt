package com.colgenerator.app

import android.os.Build
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import com.colgenerator.nativebridge.NativeEngineBridge
import java.io.File
import java.security.MessageDigest
import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assume.assumeTrue
import org.junit.Test
import org.junit.runner.RunWith

@RunWith(AndroidJUnit4::class)
class RealDffParityInstrumentedTest {

    @Test
    fun realDffMatchesHostCppOutputAndWritesUnifiedVerificationReport() {
        val instrumentation = InstrumentationRegistry.getInstrumentation()
        val targetContext = instrumentation.targetContext
        val reportFile = File(targetContext.filesDir, REPORT_FILE_NAME)
        val expectedFixtureSha = EXPECTED_FIXTURE_SHA256
        val expectedFixtureBytes = EXPECTED_FIXTURE_BYTES
        val runtimeStatus = if (
            NativeEngineBridge.ensureLoaded().isSuccess &&
            NativeEngineBridge.getContractVersion() == "colgen-contract-v0.2.0"
        ) "PASS" else "FAIL"
        val hostReportText = runCatching {
            instrumentation.context.assets.open(HOST_REPORT_ASSET_NAME).bufferedReader().use { it.readText() }
        }.getOrNull()
        val hostReport = hostReportText?.let { runCatching { JSONObject(it) }.getOrNull() }
        val hostEngine = hostReport?.optJSONObject("engine")
        val executionId = hostReport?.optString("execution_id")?.takeIf { !it.isNullOrBlank() }
        val provenance = hostReport?.optJSONObject("provenance")
        val runId = hostEngine?.optString("run_id")?.takeIf { !it.isNullOrBlank() }
        val runAttempt = hostEngine?.optString("run_attempt")?.takeIf { !it.isNullOrBlank() }

        val fixtureBytes = runCatching {
            instrumentation.context.assets.open(FIXTURE_ASSET_NAME).use { it.readBytes() }
        }.getOrNull()

        if (fixtureBytes == null) {
            writeReport(
                reportFile = reportFile,
                fixtureSha = expectedFixtureSha,
                fixtureBytes = expectedFixtureBytes,
                status = "BLOCKED",
                runtimeStatus = runtimeStatus,
                executionId = executionId,
                provenance = provenance,
                runId = runId,
                runAttempt = runAttempt,
                message = "Real DFF asset was not supplied to this instrumentation run.",
                differences = JSONArray(),
                details = JSONObject()
            )
            assumeTrue("Real DFF fixture asset is not present.", false)
            return
        }

        if (hostReport == null) {
            writeReport(
                reportFile = reportFile,
                fixtureSha = sha256(fixtureBytes),
                fixtureBytes = fixtureBytes.size,
                status = "BLOCKED",
                runtimeStatus = runtimeStatus,
                message = "Host C++ verification report was not packaged for this Android run.",
                differences = JSONArray(),
                details = JSONObject()
            )
            assumeTrue("Host C++ verification report asset is not present.", false)
            return
        }

        val hostFixture = hostReport.getJSONObject("fixture")
        val hostStages = hostReport.getJSONObject("stages")
        val hostDff = hostStages.getJSONObject("dff_intake")
        val hostCol = hostStages.getJSONObject("col3_generation")

        val fixtureSha = sha256(fixtureBytes)
        val differences = JSONArray()
        addDifferenceIf(
            differences,
            fixtureSha != expectedFixtureSha || fixtureBytes.size != expectedFixtureBytes,
            "DIFF_FIXTURE_IDENTITY",
            "$.fixture",
            JSONObject()
                .put("sha256", expectedFixtureSha)
                .put("byte_size", expectedFixtureBytes),
            JSONObject()
                .put("sha256", fixtureSha)
                .put("byte_size", fixtureBytes.size),
            "Android instrumentation did not receive the pinned DFF bytes."
        )
        addDifferenceIf(
            differences,
            fixtureSha != hostFixture.optString("sha256") ||
                fixtureBytes.size != hostFixture.optInt("byte_size"),
            "DIFF_ANDROID_FIXTURE_PARITY",
            "$.fixture",
            JSONObject()
                .put("sha256", hostFixture.optString("sha256"))
                .put("byte_size", hostFixture.optInt("byte_size")),
            JSONObject()
                .put("sha256", fixtureSha)
                .put("byte_size", fixtureBytes.size),
            "Android and host C++ did not process identical DFF bytes."
        )
        addDifferenceIf(
            differences,
            hostEngine.optString("commit") != BuildConfig.COLGEN_GIT_SHA,
            "DIFF_ANDROID_COMMIT_PARITY",
            "$.engine.commit",
            hostEngine.optString("commit"),
            BuildConfig.COLGEN_GIT_SHA,
            "Android and host binaries were not built from the same source commit."
        )

        val result = try {
            NativeEngineBridge.processDff(
                payload = fixtureBytes,
                modelName = "barrio3b_lae",
                modelId = 43
            ).getOrThrow()
        } catch (error: Throwable) {
            addDifference(
                differences,
                "DIFF_ANDROID_NATIVE_EXECUTION",
                "$.android_runtime.execution",
                "successful native DFF processing",
                "${error.javaClass.simpleName}: ${error.message ?: "no message"}",
                "Android C++ core failed to process the pinned DFF."
            )
            writeReport(
                reportFile = reportFile,
                fixtureSha = fixtureSha,
                fixtureBytes = fixtureBytes.size,
                status = "FAIL",
                runtimeStatus = runtimeStatus,
                executionId = executionId,
                provenance = provenance,
                runId = hostEngine.optString("run_id"),
                runAttempt = hostEngine.optString("run_attempt"),
                message = "Android native DFF processing failed.",
                differences = differences,
                details = JSONObject()
                    .put("abi", Build.SUPPORTED_ABIS.firstOrNull() ?: "unknown")
                    .put("device", Build.MODEL)
            )
            throw AssertionError("Android native DFF processing failed.", error)
        }

        val colSha = sha256(result.colBytes)
        addDifferenceIf(
            differences,
            result.inputVertexCount != hostDff.optInt("vertices"),
            "DIFF_ANDROID_VERTEX_COUNT",
            "$.android_runtime.inputVertexCount",
            hostDff.optInt("vertices"),
            result.inputVertexCount,
            "Android source vertex count differs from host C++."
        )
        addDifferenceIf(
            differences,
            result.inputTriangleCount != hostDff.optInt("binmesh_triangles"),
            "DIFF_ANDROID_TRIANGLE_COUNT",
            "$.android_runtime.inputTriangleCount",
            hostDff.optInt("binmesh_triangles"),
            result.inputTriangleCount,
            "Android source triangle count differs from host C++."
        )
        addDifferenceIf(
            differences,
            result.geometryCount != hostDff.optInt("geometries"),
            "DIFF_ANDROID_GEOMETRY_COUNT",
            "$.android_runtime.geometryCount",
            hostDff.optInt("geometries"),
            result.geometryCount,
            "Android Geometry count differs from host C++."
        )
        addDifferenceIf(
            differences,
            result.atomicCount != hostDff.optInt("atomics"),
            "DIFF_ANDROID_ATOMIC_COUNT",
            "$.android_runtime.atomicCount",
            hostDff.optInt("atomics"),
            result.atomicCount,
            "Android Atomic count differs from host C++."
        )
        addDifferenceIf(
            differences,
            result.generatedFaces != hostCol.optInt("faces"),
            "DIFF_ANDROID_COL3_FACE_COUNT",
            "$.android_runtime.generatedFaces",
            hostCol.optInt("faces"),
            result.generatedFaces,
            "Android COL3 face count differs from host C++."
        )
        addDifferenceIf(
            differences,
            colSha != hostCol.optString("sha256"),
            "DIFF_ANDROID_COL3_HASH",
            "$.android_runtime.col3.sha256",
            hostCol.optString("sha256"),
            colSha,
            "Android COL3 bytes differ from host C++ output."
        )

        val status = if (differences.length() == 0) "PASS" else "FAIL"
        val details = JSONObject()
            .put("abi", Build.SUPPORTED_ABIS.firstOrNull() ?: "unknown")
            .put("device", Build.MODEL)
            .put("sdk_int", Build.VERSION.SDK_INT)
            .put("input_vertices", result.inputVertexCount)
            .put("input_triangles", result.inputTriangleCount)
            .put("geometries", result.geometryCount)
            .put("atomics", result.atomicCount)
            .put("generated_faces", result.generatedFaces)
            .put("generated_spheres", result.generatedSpheres)
            .put("generated_boxes", result.generatedBoxes)
            .put("col3_byte_size", result.colBytes.size)
            .put("col3_sha256", colSha)
            .put("host_commit", hostEngine.optString("commit"))

        writeReport(
            reportFile = reportFile,
            fixtureSha = fixtureSha,
            fixtureBytes = fixtureBytes.size,
            status = status,
            runtimeStatus = runtimeStatus,
            executionId = executionId,
            provenance = provenance,
            runId = hostEngine.optString("run_id"),
            runAttempt = hostEngine.optString("run_attempt"),
            message = if (status == "PASS") {
                "Android JNI executed the same C++ core and reproduced the host COL3 bytes."
            } else {
                "Android output differs from the host C++ verification baseline."
            },
            differences = differences,
            details = details
        )

        assertEquals("Android native runtime parity failed: $differences", "PASS", status)
        assertTrue("Android COL3 output must not be empty.", result.colBytes.isNotEmpty())
    }

    private fun writeReport(
        reportFile: File,
        fixtureSha: String,
        fixtureBytes: Int,
        status: String,
        runtimeStatus: String,
        executionId: String? = null,
        provenance: JSONObject? = null,
        runId: String? = null,
        runAttempt: String? = null,
        message: String,
        differences: JSONArray,
        details: JSONObject
    ) {
        val report = JSONObject()
            .put("schema", "colgen.verification.v1")
.put("contract_version", "1.0.0")
            .put(
                "fixture",
                JSONObject()
                    .put("id", "barrio3b_lae")
                    .put("sha256", fixtureSha)
                    .put("byte_size", fixtureBytes)
                    .put("source", "androidTest fixture asset")
            )
            .put(
                "engine",
                JSONObject()
                    .put("language", "C++20")
                    .put("commit", BuildConfig.COLGEN_GIT_SHA)
                    .put("abi", Build.SUPPORTED_ABIS.firstOrNull() ?: "unknown")
                    .put("device", Build.MODEL)
            )
            .put(
                "stages",
                JSONObject()
                    .put(
                        "android_runtime",
                        JSONObject()
                            .put("status", runtimeStatus)
                            .put("native_contract_version", "colgen-contract-v0.2.0")
                            .put("details", details)
                    )
                    .put(
                        "android_dff_parity",
                        JSONObject()
                            .put("status", status)
                            .put("message", message)
                            .put("details", details)
                    )
            )
            .put("differences", differences)
            .put(
                "release_gate",
                JSONObject()
                    .put("status", if (status == "FAIL") "FAIL" else "BLOCKED")
                    .put(
                        "message",
                        if (status == "PASS") {
                            "Android lane passed; host and independent oracle results must be merged before release."
                        } else {
                            message
                        }
                    )
            )
        executionId?.let { report.put("execution_id", it) }
        provenance?.let { report.put("provenance", JSONObject(it.toString())) }
        runId?.takeIf { it.isNotBlank() }?.let { report.getJSONObject("engine").put("run_id", it) }
        runAttempt?.takeIf { it.isNotBlank() }?.let { report.getJSONObject("engine").put("run_attempt", it) }
        check(!reportFile.exists()) { "Refusing to overwrite existing Android verification report: $reportFile" }
        reportFile.writeText(report.toString(2))
    }

    private fun addDifferenceIf(
        differences: JSONArray,
        condition: Boolean,
        code: String,
        path: String,
        hostValue: Any,
        androidValue: Any,
        message: String
    ) {
        if (condition) addDifference(differences, code, path, hostValue, androidValue, message)
    }

    private fun addDifference(
        differences: JSONArray,
        code: String,
        path: String,
        hostValue: Any,
        androidValue: Any,
        message: String
    ) {
        differences.put(
            JSONObject()
                .put("code", code)
                .put("severity", "CRITICAL")
                .put("path", path)
                .put("message", message)
                .put("cpp_value", hostValue)
                .put("reference_value", androidValue)
        )
    }

    private fun sha256(bytes: ByteArray): String =
        MessageDigest.getInstance("SHA-256")
            .digest(bytes)
            .joinToString("") { byte -> "%02x".format(byte.toInt() and 0xFF) }

    private companion object {
        const val FIXTURE_ASSET_NAME = "barrio3b_lae.dff"
        const val HOST_REPORT_ASSET_NAME = "host-verification.json"
        const val REPORT_FILE_NAME = "colgen-android-verification.json"
        const val EXPECTED_FIXTURE_BYTES = 83478
        const val EXPECTED_FIXTURE_SHA256 =
            "2f85548bf5cc02153fb1cb472963a1f8a67bb6cf22c49f1972a53d4136cd5396"
    }
}
