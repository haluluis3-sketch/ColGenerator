package com.colgenerator.nativebridge

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.concurrent.atomic.AtomicBoolean

/**
 * A value returned by the native payload inspection contract.
 *
 * The checksum is FNV-1a 32-bit and is independently recomputed in Kotlin
 * before a successful result is returned to the caller.
 */
data class DffCollisionResult(
    val inputVertexCount: Int,
    val inputTriangleCount: Int,
    val geometryCount: Int,
    val atomicCount: Int,
    val generatedSpheres: Int,
    val generatedBoxes: Int,
    val generatedFaces: Int,
    val validationLevelCode: Int,
    val validationStatusCode: Int,
    val colBytes: ByteArray
)

data class NativePayloadSummary(
    val byteCount: Int,
    val checksumFnv1a32: Long,
    val firstByteUnsigned: Int?,
    val lastByteUnsigned: Int?
)

data class GeometryBounds3d(
    val minX: Double,
    val minY: Double,
    val minZ: Double,
    val maxX: Double,
    val maxY: Double,
    val maxZ: Double
)

data class GeometryAnalysisSummary(
    val inputVertexCount: Int,
    val inputTriangleCount: Int,
    val cleanVertexCount: Int,
    val validTriangleCount: Int,
    val invalidIndexTriangleCount: Int,
    val degenerateTriangleCount: Int,
    val zeroAreaTriangleCount: Int,
    val duplicateVertexCount: Int,
    val boundaryEdgeCount: Int,
    val nonManifoldEdgeCount: Int,
    val connectedComponentCount: Int,
    val protectedOpeningCount: Int,
    val validationStatusCode: Int,
    val validationLevelCode: Int,
    val structuralAnalysisOk: Boolean,
    val structuralStatusCode: Int,
    val bounds: GeometryBounds3d?,
    val minOpeningClearance: Double?,
    val maxOpeningClearance: Double?,
    val diagnosticErrorCount: Int
)

object NativeEngineBridge {

    private const val UNLOADED = "UNLOADED"
    private val libraryLoaded = AtomicBoolean(false)

    @Volatile
    private var loadError: String? = null

    fun ensureLoaded(): Result<Unit> {
        if (libraryLoaded.get()) {
            return Result.success(Unit)
        }

        return synchronized(this) {
            if (libraryLoaded.get()) {
                return@synchronized Result.success(Unit)
            }

            try {
                System.loadLibrary("colgen_jni")
                libraryLoaded.set(true)
                loadError = null
                Result.success(Unit)
            } catch (error: LinkageError) {
                val message = error.message ?: "Failed to load native library colgen_jni."
                loadError = message
                Result.failure(IllegalStateException(message, error))
            } catch (error: SecurityException) {
                val message = error.message ?: "Loading native library colgen_jni was denied."
                loadError = message
                Result.failure(IllegalStateException(message, error))
            }
        }
    }

    fun lastLoadError(): String? = loadError

    fun getContractVersion(): String {
        if (ensureLoaded().isFailure) return UNLOADED

        return try {
            nativeGetContractVersion().takeIf { it.isNotBlank() } ?: UNLOADED
        } catch (_: LinkageError) {
            UNLOADED
        } catch (_: RuntimeException) {
            UNLOADED
        }
    }

    /**
     * Reconstructs an indexed triangle mesh and runs structural negative-space analysis.
     *
     * Input arrays are flat: XYZ triples for vertices and index triples for triangles.
     * The native result uses a fixed, versioned 27-double schema validated below.
     */
    fun analyzeGeometry(
        modelName: String,
        verticesXyz: DoubleArray,
        triangleIndices: IntArray
    ): Result<GeometryAnalysisSummary> {
        if (modelName.isBlank()) {
            return Result.failure(IllegalArgumentException("Geometry model name must not be blank."))
        }
        if (verticesXyz.size % 3 != 0 || triangleIndices.size % 3 != 0) {
            return Result.failure(
                IllegalArgumentException("Vertices and triangle indices must contain complete triples.")
            )
        }
        if (verticesXyz.size > MAX_VERTEX_VALUES || triangleIndices.size > MAX_TRIANGLE_INDICES) {
            return Result.failure(IllegalArgumentException("Geometry input exceeds the JNI safety limits."))
        }
        if (triangleIndices.any { it < 0 }) {
            return Result.failure(IllegalArgumentException("Triangle indices must be non-negative."))
        }

        val loadResult = ensureLoaded()
        if (loadResult.isFailure) {
            return Result.failure(
                loadResult.exceptionOrNull()
                    ?: IllegalStateException("Native library could not be loaded.")
            )
        }

        return try {
            val values = nativeAnalyzeGeometry(modelName, verticesXyz, triangleIndices)
                ?: return Result.failure(IllegalStateException("Native geometry analysis returned null."))
            if (values.size != GEOMETRY_RESULT_SIZE || values[0] != GEOMETRY_RESULT_SCHEMA.toDouble()) {
                return Result.failure(IllegalStateException("Native geometry result schema is invalid."))
            }

            val counts = (1..12).map { index -> checkedCount(values[index], "geometry result[$index]") }
            val validationStatus = checkedEnum(values[13], 0..4, "validation status")
            val validationLevel = checkedEnum(values[14], 1..5, "validation level")
            val structuralOk = checkedFlag(values[15], "structural analysis flag")
            val structuralStatus = checkedEnum(values[16], 0..4, "structural status")
            val boundsFlag = checkedFlag(values[17], "bounds flag")
            val bounds = if (boundsFlag) {
                val coordinates = values.slice(18..23)
                if (coordinates.any { !it.isFinite() }) {
                    throw IllegalStateException("Native geometry bounds contain non-finite coordinates.")
                }
                if (coordinates[0] > coordinates[3] ||
                    coordinates[1] > coordinates[4] ||
                    coordinates[2] > coordinates[5]
                ) {
                    throw IllegalStateException("Native geometry bounds are inverted.")
                }
                GeometryBounds3d(
                    minX = coordinates[0], minY = coordinates[1], minZ = coordinates[2],
                    maxX = coordinates[3], maxY = coordinates[4], maxZ = coordinates[5]
                )
            } else {
                null
            }
            val minClearance = checkedOptionalMetric(values[24], "minimum opening clearance")
            val maxClearance = checkedOptionalMetric(values[25], "maximum opening clearance")
            if ((minClearance == null) != (maxClearance == null) ||
                (minClearance != null && maxClearance != null && minClearance > maxClearance)
            ) {
                throw IllegalStateException("Native opening clearance range is inconsistent.")
            }
            val errorCount = checkedCount(values[26], "diagnostic error count")

            if (counts[0] != verticesXyz.size / 3 ||
                counts[1] != triangleIndices.size / 3 ||
                counts[11] > counts[1]
            ) {
                throw IllegalStateException("Native geometry result does not match the submitted mesh.")
            }

            Result.success(
                GeometryAnalysisSummary(
                    inputVertexCount = counts[0],
                    inputTriangleCount = counts[1],
                    cleanVertexCount = counts[2],
                    validTriangleCount = counts[3],
                    invalidIndexTriangleCount = counts[4],
                    degenerateTriangleCount = counts[5],
                    zeroAreaTriangleCount = counts[6],
                    duplicateVertexCount = counts[7],
                    boundaryEdgeCount = counts[8],
                    nonManifoldEdgeCount = counts[9],
                    connectedComponentCount = counts[10],
                    protectedOpeningCount = counts[11],
                    validationStatusCode = validationStatus,
                    validationLevelCode = validationLevel,
                    structuralAnalysisOk = structuralOk,
                    structuralStatusCode = structuralStatus,
                    bounds = bounds,
                    minOpeningClearance = minClearance,
                    maxOpeningClearance = maxClearance,
                    diagnosticErrorCount = errorCount
                )
            )
        } catch (error: LinkageError) {
            Result.failure(IllegalStateException("JNI geometry analysis is unavailable.", error))
        } catch (error: RuntimeException) {
            Result.failure(error)
        }
    }

    /**
     * Sends a byte array to C++ and verifies the summary returned over JNI.
     *
     * Null is rejected explicitly. Empty arrays are valid and produce an
     * empty summary with the FNV-1a offset basis and null boundary bytes.
     */
    fun inspectPayload(payload: ByteArray?): Result<NativePayloadSummary> {
        if (payload == null) {
            return Result.failure(IllegalArgumentException("Payload must not be null."))
        }

        val loadResult = ensureLoaded()
        if (loadResult.isFailure) {
            return Result.failure(
                loadResult.exceptionOrNull()
                    ?: IllegalStateException("Native library could not be loaded.")
            )
        }

        val nativeValues = try {
            nativeInspectPayload(payload)
        } catch (error: LinkageError) {
            return Result.failure(IllegalStateException("JNI payload operation is unavailable.", error))
        } catch (error: RuntimeException) {
            return Result.failure(IllegalStateException("JNI payload operation failed.", error))
        } ?: return Result.failure(IllegalStateException("Native payload operation returned null."))

        if (nativeValues.size != NATIVE_PAYLOAD_RESULT_SIZE) {
            return Result.failure(
                IllegalStateException(
                    "Native payload result has ${nativeValues.size} fields; expected $NATIVE_PAYLOAD_RESULT_SIZE."
                )
            )
        }

        val expectedChecksum = checksumFnv1a32(payload)
        val expectedFirst = payload.firstOrNull()?.toInt()?.and(0xFF)?.toLong() ?: EMPTY_BOUNDARY_BYTE
        val expectedLast = payload.lastOrNull()?.toInt()?.and(0xFF)?.toLong() ?: EMPTY_BOUNDARY_BYTE

        if (nativeValues[0] != payload.size.toLong() ||
            nativeValues[1] != expectedChecksum ||
            nativeValues[2] != expectedFirst ||
            nativeValues[3] != expectedLast
        ) {
            return Result.failure(
                IllegalStateException("Native payload summary did not match the Kotlin-side verification.")
            )
        }

        return Result.success(
            NativePayloadSummary(
                byteCount = payload.size,
                checksumFnv1a32 = nativeValues[1],
                firstByteUnsigned = nativeValues[2].takeUnless { it == EMPTY_BOUNDARY_BYTE }?.toInt(),
                lastByteUnsigned = nativeValues[3].takeUnless { it == EMPTY_BOUNDARY_BYTE }?.toInt()
            )
        )
    }

    /**
     * Runs the supported non-native DFF -> canonical mesh -> collision -> COL3 pipeline.
     * The packet returned by JNI is versioned and independently checked before exposing bytes.
     */
    fun processDff(
        payload: ByteArray,
        modelName: String,
        modelId: Int = 0
    ): Result<DffCollisionResult> {
        if (payload.isEmpty() || payload.size > MAX_DFF_BYTES) {
            return Result.failure(IllegalArgumentException("DFF size must be in the range 1..256 MiB."))
        }
        if (modelName.isBlank()) {
            return Result.failure(IllegalArgumentException("Model name must not be blank."))
        }
        if (modelId !in 0..65535) {
            return Result.failure(IllegalArgumentException("COL model ID must be in the range 0..65535."))
        }
        val loadResult = ensureLoaded()
        if (loadResult.isFailure) {
            return Result.failure(loadResult.exceptionOrNull()
                ?: IllegalStateException("Native library could not be loaded."))
        }
        return try {
            val packet = nativeProcessDff(payload, modelName, modelId)
                ?: return Result.failure(IllegalStateException("Native DFF pipeline returned null."))
            if (packet.size < DFF_PACKET_HEADER_SIZE ||
                packet[0] != 'C'.code.toByte() ||
                packet[1] != 'G'.code.toByte() ||
                packet[2] != 'D'.code.toByte() ||
                packet[3] != '1'.code.toByte()
            ) {
                return Result.failure(IllegalStateException("Native DFF packet magic or size is invalid."))
            }
            val buffer = ByteBuffer.wrap(packet).order(ByteOrder.LITTLE_ENDIAN)
            buffer.position(4)
            val version = buffer.int
            if (version != DFF_PACKET_VERSION) {
                return Result.failure(IllegalStateException("Unsupported native DFF packet version: $version."))
            }
            val inputVertices = buffer.int
            val inputTriangles = buffer.int
            val spheres = buffer.int
            val boxes = buffer.int
            val faces = buffer.int
            val colByteCount = buffer.int
            val geometryCount = buffer.int
            val atomicCount = buffer.int
            val validationLevel = buffer.int
            val validationStatus = buffer.int
            val counts = listOf(inputVertices, inputTriangles, spheres, boxes, faces,
                colByteCount, geometryCount, atomicCount)
            if (counts.any { it < 0 } ||
                inputVertices == 0 || inputTriangles == 0 ||
                geometryCount == 0 || atomicCount == 0 ||
                colByteCount != packet.size - DFF_PACKET_HEADER_SIZE ||
                validationLevel !in 1..5 || validationStatus !in 0..4
            ) {
                return Result.failure(IllegalStateException("Native DFF packet metadata violates its contract."))
            }
            val colBytes = ByteArray(colByteCount)
            buffer.get(colBytes)
            if (colBytes.size < 4 ||
                colBytes[0] != 'C'.code.toByte() ||
                colBytes[1] != 'O'.code.toByte() ||
                colBytes[2] != 'L'.code.toByte() ||
                colBytes[3] != '3'.code.toByte()
            ) {
                return Result.failure(IllegalStateException("Native output is not a COL3 file."))
            }
            Result.success(
                DffCollisionResult(
                    inputVertexCount = inputVertices,
                    inputTriangleCount = inputTriangles,
                    geometryCount = geometryCount,
                    atomicCount = atomicCount,
                    generatedSpheres = spheres,
                    generatedBoxes = boxes,
                    generatedFaces = faces,
                    validationLevelCode = validationLevel,
                    validationStatusCode = validationStatus,
                    colBytes = colBytes
                )
            )
        } catch (error: LinkageError) {
            Result.failure(IllegalStateException("JNI DFF processing is unavailable.", error))
        } catch (error: RuntimeException) {
            Result.failure(error)
        }
    }

    private fun checkedCount(value: Double, label: String): Int {
        if (!value.isFinite() || value < 0.0 || value > Int.MAX_VALUE.toDouble() || value % 1.0 != 0.0) {
            throw IllegalStateException("Native $label is outside the integer contract.")
        }
        return value.toInt()
    }

    private fun checkedEnum(value: Double, allowed: IntRange, label: String): Int {
        val code = checkedCount(value, label)
        if (code !in allowed) throw IllegalStateException("Native $label code is unsupported.")
        return code
    }

    private fun checkedFlag(value: Double, label: String): Boolean {
        if (value != 0.0 && value != 1.0) throw IllegalStateException("Native $label is not boolean.")
        return value == 1.0
    }

    private fun checkedOptionalMetric(value: Double, label: String): Double? {
        if (value == -1.0) return null
        if (!value.isFinite() || value < 0.0) throw IllegalStateException("Native $label is invalid.")
        return value
    }

    private fun checksumFnv1a32(bytes: ByteArray): Long {
        var checksum = FNV1A_32_OFFSET_BASIS
        for (byte in bytes) {
            checksum = ((checksum xor (byte.toInt() and 0xFF).toLong()) * FNV1A_32_PRIME) and UINT32_MASK
        }
        return checksum
    }

    private external fun nativeGetContractVersion(): String
    private external fun nativeAnalyzeGeometry(
        modelName: String,
        verticesXyz: DoubleArray,
        triangleIndices: IntArray
    ): DoubleArray?

    private external fun nativeInspectPayload(payload: ByteArray): LongArray?
    private external fun nativeProcessDff(payload: ByteArray, modelName: String, modelId: Int): ByteArray?

    private const val GEOMETRY_RESULT_SCHEMA = 1
    private const val GEOMETRY_RESULT_SIZE = 27
    private const val MAX_VERTEX_VALUES = 3_000_000
    private const val MAX_TRIANGLE_INDICES = 6_000_000
    private const val NATIVE_PAYLOAD_RESULT_SIZE = 4
    private const val MAX_DFF_BYTES = 256 * 1024 * 1024
    private const val DFF_PACKET_HEADER_SIZE = 48
    private const val DFF_PACKET_VERSION = 1
    private const val EMPTY_BOUNDARY_BYTE = -1L
    private const val FNV1A_32_OFFSET_BASIS = 2_166_136_261L
    private const val FNV1A_32_PRIME = 16_777_619L
    private const val UINT32_MASK = 0xFFFF_FFFFL
}
