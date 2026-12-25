package com.colgenerator.nativebridge

import java.util.concurrent.atomic.AtomicBoolean

object NativeEngineBridge {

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
            } catch (t: Throwable) {
                val msg = t.message ?: "Failed to load native library colgen_jni"
                loadError = msg
                Result.failure(IllegalStateException(msg, t))
            }
        }
    }

    fun getContractVersion(): String {
        ensureLoaded().getOrElse { return "UNLOADED" }
        return nativeGetContractVersion()
    }

    fun probeCanonicalContract(modelName: String): Boolean {
        if (modelName.isBlank()) return false
        ensureLoaded().getOrElse { return false }
        return nativeProbeCanonicalContract(modelName)
    }

    private external fun nativeGetContractVersion(): String
    private external fun nativeProbeCanonicalContract(modelName: String): Boolean
}