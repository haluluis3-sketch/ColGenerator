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
    private native double[] nativeAnalyzeGeometry(String modelName, double[] verticesXyz, int[] triangleIndices);
    private native long[] nativeInspectPayload(byte[] payload);
    private native void nativeThrowForTest();

    public static void main(String[] args) throws Exception {
        NativeEngineBridge bridge = new NativeEngineBridge();

        require("colgen-contract-v0.2.0".equals(bridge.nativeGetContractVersion()),
                "contract version mismatch");
        verifyNativeGeometryAnalysis(bridge);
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

    private static void verifyNativeGeometryAnalysis(NativeEngineBridge bridge) {
        double[] vertices = {
                -0.5, 0.0, 0.0,  1.5, 0.0, 0.0,
                 1.5, 0.0, 2.6, -0.5, 0.0, 2.6,
                 0.0, 0.0, 0.2,  1.0, 0.0, 0.2,
                 1.0, 0.0, 2.2,  0.0, 0.0, 2.2
        };
        int[] triangles = {
                0, 1, 5,  0, 5, 4,
                1, 2, 6,  1, 6, 5,
                2, 3, 7,  2, 7, 6,
                3, 0, 4,  3, 4, 7
        };

        double[] result = bridge.nativeAnalyzeGeometry("arm64-doorway-fixture", vertices, triangles);
        require(result != null && result.length == 27, "native geometry result shape mismatch");
        require(result[0] == 1.0, "native geometry result schema mismatch");
        require(result[1] == 8.0 && result[2] == 8.0, "native input counts mismatch");
        require(result[3] == 8.0 && result[4] == 8.0, "native reconstructed mesh counts mismatch");
        require(result[5] == 0.0 && result[6] == 0.0 && result[7] == 0.0,
                "valid fixture was reported as malformed");
        require(result[11] == 1.0, "connected component count mismatch");
        require(result[12] == 1.0, "doorway opening was not detected");
        require(result[15] == 1.0, "structural analysis did not complete");
        require(result[17] == 1.0, "geometry bounds are missing");
        require(Math.abs(result[18] - (-0.5)) < 1e-9, "minimum X bound mismatch");
        require(Math.abs(result[21] - 1.5) < 1e-9, "maximum X bound mismatch");
        require(Math.abs(result[23] - 2.6) < 1e-9, "maximum Z bound mismatch");
        require(result[24] > 0.9 && result[24] < 1.1, "doorway clearance mismatch");

        try {
            bridge.nativeAnalyzeGeometry("negative-index", vertices, new int[] {-1, 0, 0});
            throw new AssertionError("negative triangle indices must be rejected");
        } catch (IllegalArgumentException expected) {
            // Invalid index sign is rejected at the JNI boundary.
        }

        double[] invalid = bridge.nativeAnalyzeGeometry(
                "out-of-range-index",
                new double[] {0, 0, 0, 1, 0, 0, 0, 1, 0},
                new int[] {0, 1, 99}
        );
        require(invalid != null && invalid[5] == 1.0 && invalid[4] == 0.0,
                "out-of-range indices were not reported by reconstruction");
        require(invalid[15] == 0.0 && invalid[12] == 0.0,
                "structural analysis ran on invalid reconstructed geometry");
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
        double[] meshVertices = {
                -0.5, 0.0, 0.0,  1.5, 0.0, 0.0,
                 1.5, 0.0, 2.6, -0.5, 0.0, 2.6,
                 0.0, 0.0, 0.2,  1.0, 0.0, 0.2,
                 1.0, 0.0, 2.2,  0.0, 0.0, 2.2
        };
        int[] meshTriangles = {
                0, 1, 5,  0, 5, 4,
                1, 2, 6,  1, 6, 5,
                2, 3, 7,  2, 7, 6,
                3, 0, 4,  3, 4, 7
        };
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
                    double[] geometry = bridge.nativeAnalyzeGeometry(
                            "concurrent-arm64-doorway-" + taskIndex, meshVertices, meshTriangles);
                    return summary != null
                            && summary.length == 4
                            && summary[0] == data.length
                            && summary[1] == fnv1a32(data)
                            && geometry != null
                            && geometry.length == 27
                            && geometry[12] == 1.0
                            && geometry[15] == 1.0;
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
