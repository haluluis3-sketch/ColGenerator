package com.colgenerator.app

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
    fun nativeCallFlowReturnsDataVerifiedByKotlin() {
        assertTrue(NativeEngineBridge.ensureLoaded().isSuccess)
        assertEquals("colgen-contract-v0.1.0", NativeEngineBridge.getContractVersion())
        assertTrue(NativeEngineBridge.probeCanonicalContract("arm64-native-fixture"))
        assertTrue(NativeEngineBridge.probeCanonicalContract("Model Ω / vehicle"))
        assertFalse(NativeEngineBridge.probeCanonicalContract(""))
        assertFalse(NativeEngineBridge.probeCanonicalContract("   "))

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

        val probeMethod = NativeEngineBridge::class.java.getDeclaredMethod(
            "nativeProbeCanonicalContract",
            String::class.java
        )
        probeMethod.isAccessible = true
        assertEquals(false, probeMethod.invoke(NativeEngineBridge, null))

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
                    summary.byteCount == payload.size &&
                        summary.checksumFnv1a32 == fnv1a32(payload) &&
                        NativeEngineBridge.getContractVersion() == "colgen-contract-v0.1.0"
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
                assertEquals("colgen-contract-v0.1.0", NativeEngineBridge.getContractVersion())
                assertTrue(NativeEngineBridge.inspectPayload(byteArrayOf(9, 8, 7)).isSuccess)
            }
        }
    }

    private fun fnv1a32(bytes: ByteArray): Long {
        var checksum = 2_166_136_261L
        for (byte in bytes) {
            checksum = ((checksum xor (byte.toInt() and 0xFF).toLong()) * 16_777_619L) and 0xFFFF_FFFFL
        }
        return checksum
    }
}
