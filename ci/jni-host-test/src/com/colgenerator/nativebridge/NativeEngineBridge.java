package com.colgenerator.nativebridge;

import java.lang.reflect.Method;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.Callable;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;
import java.util.concurrent.Future;

/**
 * ARM64 Linux/JVM smoke harness for the exact JNI symbol names used by the
 * Android Kotlin singleton. This is complementary to Android instrumentation:
 * it validates AArch64 JNI calling conventions, not Android's Bionic loader.
 */
public final class NativeEngineBridge {
    static {
        System.loadLibrary("colgen_jni");
    }

    private native String nativeGetContractVersion();
    private native boolean nativeProbeCanonicalContract(String modelName);
    private native long[] nativeInspectPayload(byte[] payload);
    private native void nativeThrowForTest();

    public static void main(String[] args) throws Exception {
        NativeEngineBridge bridge = new NativeEngineBridge();

        require("colgen-contract-v0.1.0".equals(bridge.nativeGetContractVersion()),
                "contract version mismatch");
        require(bridge.nativeProbeCanonicalContract("arm64-host-fixture"),
                "valid model name was rejected");
        require(bridge.nativeProbeCanonicalContract("Model Ω / vehicle"),
                "UTF-8 model name was rejected");
        require(!bridge.nativeProbeCanonicalContract(null),
                "null model name must be rejected");
        require(!bridge.nativeProbeCanonicalContract(""),
                "empty model name must be rejected");
        require(bridge.nativeInspectPayload(null) == null,
                "null byte array must be rejected safely");

        verifyPayload(bridge, new byte[0]);
        verifyPayload(bridge, new byte[] {0x00, 0x01, 0x7f, (byte) 0x80, (byte) 0xff});

        byte[] large = new byte[256 * 1024];
        for (int i = 0; i < large.length; i++) {
            large[i] = (byte) (i & 0xff);
        }
        verifyPayload(bridge, large);
        verifyWrongArgumentType(bridge);
        verifyCppExceptionTranslation(bridge);
        verifyConcurrentCalls(bridge);

        System.out.println("ARM64_HOST_JNI_OK");
    }

    private static void verifyPayload(NativeEngineBridge bridge, byte[] payload) {
        long[] summary = bridge.nativeInspectPayload(payload);
        require(summary != null && summary.length == 4, "invalid native payload result shape");
        require(summary[0] == payload.length, "native byte count mismatch");
        require(summary[1] == fnv1a32(payload), "native checksum mismatch");

        long first = payload.length == 0 ? -1 : payload[0] & 0xffL;
        long last = payload.length == 0 ? -1 : payload[payload.length - 1] & 0xffL;
        require(summary[2] == first, "native first byte mismatch");
        require(summary[3] == last, "native last byte mismatch");
    }

    private static void verifyWrongArgumentType(NativeEngineBridge bridge) throws Exception {
        Method method = NativeEngineBridge.class.getDeclaredMethod("nativeInspectPayload", byte[].class);
        try {
            method.invoke(bridge, "not-a-byte-array");
            throw new AssertionError("JVM accepted an argument with the wrong JNI signature type");
        } catch (IllegalArgumentException expected) {
            // The VM rejects the incompatible reference before entering native code.
        }
    }

    private static void verifyCppExceptionTranslation(NativeEngineBridge bridge) {
        try {
            bridge.nativeThrowForTest();
            throw new AssertionError("C++ exception was not translated to a Java exception");
        } catch (IllegalStateException expected) {
            require("controlled JNI exception translation test".equals(expected.getMessage()),
                    "C++ exception message was not preserved");
        }
    }

    private static void verifyConcurrentCalls(NativeEngineBridge bridge) throws Exception {
        ExecutorService executor = Executors.newFixedThreadPool(4);
        try {
            List<Callable<Boolean>> calls = new ArrayList<>();
            for (int task = 0; task < 16; task++) {
                final int taskIndex = task;
                calls.add(() -> {
                    byte[] data = new byte[4096];
                    for (int i = 0; i < data.length; i++) {
                        data[i] = (byte) ((i + taskIndex) & 0xff);
                    }
                    long[] summary = bridge.nativeInspectPayload(data);
                    return summary != null
                            && summary.length == 4
                            && summary[0] == data.length
                            && summary[1] == fnv1a32(data);
                });
            }

            for (Future<Boolean> result : executor.invokeAll(calls)) {
                require(result.get(), "concurrent native call returned inconsistent data");
            }
        } finally {
            executor.shutdownNow();
        }
    }

    private static long fnv1a32(byte[] bytes) {
        long checksum = 2_166_136_261L;
        for (byte value : bytes) {
            checksum = ((checksum ^ (value & 0xffL)) * 16_777_619L) & 0xffff_ffffL;
        }
        return checksum;
    }

    private static void require(boolean condition, String message) {
        if (!condition) {
            throw new AssertionError(message);
        }
    }
}
