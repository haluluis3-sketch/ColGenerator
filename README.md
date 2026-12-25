# ColGenerator

Native Android engineering foundation for a future RenderWare collision (COL) workflow.

## Current status: M1 foundation

This branch contains the initial Android application shell, Kotlin domain contracts, a JNI bridge contract probe, and native C++ contract tests.

**DFF support is not implemented or claimed.** The repository does not yet contain a verified RenderWare DFF parser, parser fixtures, a DFF validation pipeline, or a COL serializer. The current JNI probe only checks that the native contract library can be loaded and that a non-empty model name can be passed through the bridge; it does not parse or validate DFF data.

Do not describe DFF import, DFF compatibility, collision generation, or GTA San Andreas compatibility as supported until the parser implementation and provenance-tracked fixtures pass automated tests.

## Repository layout

- `app/` — Android application shell.
- `core-model/` — Kotlin configuration and diagnostic contracts, with unit tests.
- `native-bridge/` — Kotlin/JNI bridge and Android CMake integration.
- `native-engine/` — C++ canonical data contracts and host-side contract tests.
- `.github/workflows/android-native-ci.yml` — Android and native CI workflow.

## Build and test

The CI workflow provisions JDK 17, Gradle 8.9, Android SDK 35, NDK 27.1, and CMake 3.22.1.

Run the same checks in an environment with those dependencies installed:

```sh
gradle :core-model:testDebugUnitTest
cmake -S native-engine -B build/native-engine -DCMAKE_BUILD_TYPE=Debug -DCOLGEN_BUILD_TESTS=ON
cmake --build build/native-engine --parallel
ctest --test-dir build/native-engine --output-on-failure
gradle :app:assembleDebug
```

The CMake host test target deliberately excludes JNI; the Android Gradle external-native build compiles the JNI shared library with the NDK.
