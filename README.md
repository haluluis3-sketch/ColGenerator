# ColGenerator

Native Android engineering foundation for a RenderWare collision (COL) workflow.

## Current status: M06 — Structural Geometry Analysis

The `foundation/bootstrap` branch contains the native geometry pipeline through M06:

- **M03 — Geometry reconstruction:** canonical static geometry, topology diagnostics, connected-component metadata, and deterministic geometry fingerprinting.
- **M04 — COL codec:** COL2/COL3 serialization and read-back validation, quantization checks, and explicit experimental opt-in for the provisional COL4 path.
- **M05 — Basic collision generation:** conservative component-level box/sphere selection with mesh-face fallback, followed by COL encode/decode validation.
- **M06 — Structural analysis:** deterministic negative-space feature IDs, planar nested boundary-loop detection, clearance estimates, candidate classification with uncertainty, and collision validation against boxes, spheres, and triangle faces.

**Verification status:** GitHub Actions run [#58](https://github.com/haluluis3-sketch/ColGenerator/actions/runs/51771064472) completed successfully. The host-native CMake build succeeded, all five CTest executables passed, Kotlin core-model unit tests passed, and `gradle :app:assembleDebug` succeeded. The final job logs for this run contain no compiler warnings or errors in the selected build output.

**Runtime status:** `ENGINE_VERIFIED` is intentionally withheld. The APK was assembled, but the app and generated COL files have not been validated in GTA San Andreas Android on the target device/runtime.

## M1.1.2 — Kotlin/JNI ARM64 verification

The `m1/jni-arm64-verification` branch adds a JNI payload-inspection contract. Kotlin sends a byte array to C++, C++ returns the byte count, FNV-1a 32-bit checksum, and unsigned boundary bytes, and Kotlin independently recomputes and validates every returned field before exposing a successful result.

The Android instrumentation suite covers contract-version lookup, canonical-contract probing, empty and null inputs at both the Kotlin wrapper and JNI boundary, unsigned byte values, a 256 KiB payload, JVM rejection of a mismatched JNI argument type, concurrent calls, Activity background/foreground transitions, and Activity recreation.

CI now performs three complementary checks: it builds and inspects the Android `arm64-v8a` shared library as an AArch64 ELF; runs the Android instrumentation suite on an Android x86_64 emulator; and compiles/runs the same JNI C++ entry points on a Linux AArch64 JVM. The Android emulator checks the Android lifecycle and app integration, while the ARM64 JVM run checks 64-bit AArch64 JNI symbol and data-transfer behavior. Neither proves Android's ARM64 Bionic loader behavior on a physical handset. Keep `ENGINE_VERIFIED` withheld until the app is tested on the intended physical Android device and target GTA runtime evidence is recorded.

Run Android instrumentation tests on a connected device or emulator with:

```sh
gradle :app:connectedDebugAndroidTest
```

## Structural-analysis behavior and limits

M06 treats detected apertures as protected negative-space constraints. The analyzer reports geometric facts separately from functional inferences. Doorway, bridge-underpass, tunnel-passage, and structural-cavity labels are candidates only; confidence and uncertainty notes remain attached to each feature.

The current detector identifies simple planar boundary loops and uses nested contours to distinguish interior apertures from exterior mesh boundaries. Branched boundary graphs, non-planar openings, self-intersecting contours, and other complex topology are not guaranteed to be reconstructed as protected apertures. Such cases remain an uncertainty requiring review.

Collision validation checks the projected opening footprint against `ColBox` and `ColSphere` primitives, and clips `ColFace` triangles to the configured clearance slab before checking footprint overlap. This is a conservative geometric constraint, not a general volumetric free-space proof or a substitute for in-engine collision testing.

When M3 supplies only an inherited `ProtectedOpening` AABB and no ordered boundary polygon, M06 uses that AABB for conservative checks. This may over-report a conflict; the diagnostic should be treated as a review requirement rather than a semantic interpretation.

**DFF import is not implemented or claimed.** The branch does not currently provide a verified RenderWare DFF import/parser pipeline with provenance-tracked DFF fixtures. Do not describe DFF import, DFF compatibility, or GTA San Andreas compatibility as supported until that pipeline and target-runtime tests exist.

## Repository layout

- `app/` — Android application shell.
- `core-model/` — Kotlin configuration and diagnostic contracts, with unit tests.
- `native-bridge/` — Kotlin/JNI bridge and Android CMake integration.
- `native-engine/` — C++ reconstruction, COL serialization, collision generation, structural analysis, and host-side tests.
- `.github/workflows/android-native-ci.yml` — Android and native CI workflow.

## Build and test

The CI workflow provisions JDK 17, Gradle 8.9, Android SDK 35, NDK 27.x, and CMake 3.22.1.

Run the same checks in an environment with those dependencies installed:

```sh
gradle :core-model:testDebugUnitTest
cmake -S native-engine -B build/native-engine -DCMAKE_BUILD_TYPE=Debug -DCOLGEN_BUILD_TESTS=ON
cmake --build build/native-engine --parallel
ctest --test-dir build/native-engine --output-on-failure
gradle :app:assembleDebug
```

The native CMake test target is a host build and excludes JNI. The Android Gradle external-native build compiles the JNI shared library with the NDK. Successful host tests and APK assembly do not establish target-runtime compatibility.
