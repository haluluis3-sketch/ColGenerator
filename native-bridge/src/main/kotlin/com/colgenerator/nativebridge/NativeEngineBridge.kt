package com.colgenerator.nativebridge

import java.util.concurrent.atomic.AtomicBoolean

/**
 * A value returned by the native payload inspection contract.
 *
 * The checksum is FNV-1a 32-bit and is independently recomputed in Kotlin
 * before a successful result is returned to the caller.
 */
data class NativePayloadSummary(
    val byteCount: Int,
    val checksumFnv1a32: Long,
    val firstByteUnsigned: Int?,
    val lastByteUnsigned: Int?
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
            nativeGetContractVersion().takeIf(String::isNotBlank) ?: UNLOADED
        } catch (_: LinkageError) {
            UNLOADED
        } catch (_: RuntimeException) {
            UNLOADED
        }
    }

    fun probeCanonicalContract(modelName: String): Boolean {
        if (modelName.isBlank() || ensureLoaded().isFailure) return false

        return try {
            nativeProbeCanonicalContract(modelName)
        } catch (_: LinkageError) {
            false
        } catch (_: RuntimeException) {
            false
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

    private fun checksumFnv1a32(bytes: ByteArray): Long {
        var checksum = FNV1A_32_OFFSET_BASIS
        for (byte in bytes) {
            checksum = ((checksum xor (byte.toInt() and 0xFF).toLong()) * FNV1A_32_PRIME) and UINT32_MASK
        }
        return checksum
    }

    private external fun nativeGetContractVersion(): String
    private external fun nativeProbeCanonicalContract(modelName: String): Boolean
    private external fun nativeInspectPayload(payload: ByteArray): LongArray?

    private companion object {
        const val NATIVE_PAYLOAD_RESULT_SIZE = 4
        const val EMPTY_BOUNDARY_BYTE = -1L
        const val FNV1A_32_OFFSET_BASIS = 2_166_136_261L
        const val FNV1A_32_PRIME = 16_777_619L
        const val UINT32_MASK = 0xFFFF_FFFFL
    }
}
