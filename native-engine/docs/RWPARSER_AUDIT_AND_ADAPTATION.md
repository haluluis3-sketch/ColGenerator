# rwparser audit and ColGenerator adaptation

## Scope and source snapshot

Audited the supplied `rwparser-main.zip` archive for Lime-blur/rwparser. The archive identifies itself as a source snapshot dated 2025-10-25. Its top-level `LICENSE` is Apache License 2.0. The project README describes an Android library for RenderWare DFF/TXD parsing and DFF-to-GLTF conversion.

This first integration deliberately does **not** vendor the upstream implementation wholesale. The ColGenerator native engine now contains an independently implemented, bounded RenderWare chunk-tree reader. It establishes a safe structural boundary before any upstream format-specific geometry decoder is adapted.

## Upstream components reviewed

- `rwparser/src/main/cpp/renderware/renderware.h` and `renderware.cpp`: chunk identifiers, `HeaderInfo`, primitive stream readers, and version decoding.
- `rwparser/src/main/cpp/renderware/dffread.cpp`: Clump, Frame, Geometry, Material, Texture, and extension parsing.
- `oglnative.cpp`, `ps2native.cpp`, and `xboxnative.cpp`: platform-specific native geometry paths.
- `modelparse.cpp`: JNI file-path-based text dump API.
- `modelconvert.cpp`: JNI GLTF conversion API.
- `utils/jniutils.cpp` and `utils/utils.cpp`: JNI string and stream helpers.
- `rwparser/src/main/cpp/CMakeLists.txt`, `.gitmodules`, and module Gradle build: native build and submodule requirements.

## Concrete audit findings

1. **Chunk header reads are not exact-read checked.** `HeaderInfo::read` reads 12 bytes and checks `eof()`, but does not verify `gcount() == 12`. A short header must be rejected explicitly.
2. **Nested parsing is not bounded by the parent chunk end.** DFF readers use `seekg`, `tellg`, and stream reads while relying on declared lengths. A malformed child can move the stream beyond the enclosing chunk unless every operation is checked against a parent boundary.
3. **File-controlled counts drive allocations.** For example, `Geometry::read` resizes arrays from `vertexCount`, `triangleCount`, and material counts before proving the corresponding payload bytes exist or remain within configured resource limits.
4. **Several stream reads are not checked immediately.** Truncated vertex, UV, face, skin, native geometry, and extension payloads can leave partially initialized model state.
5. **JNI string ownership is incomplete in the upstream helper.** `jniutils::to_char_ptr` returns `GetStringUTFChars` without a corresponding `ReleaseStringUTFChars` in the shown JNI entry points.
6. **Fatal process termination exists in parser code.** `ChunkNotFound` calls `exit(1)`; a library parser must return a structured error instead of terminating the host application.
7. **Build reproducibility is incomplete from the supplied archive.** The CMake file unconditionally calls `add_subdirectory(dff_converter)`, and `.gitmodules` points to `SimoSbara/dff_converter`, but the supplied ZIP contains an empty submodule directory. Its source and license therefore need a separate pinned audit before conversion code can be included.
8. **The current public Kotlin API is path-oriented and output-oriented.** It writes textual dumps or GLTF files. ColGenerator needs a typed geometry result and a SAF `Uri` import layer; this adapter is not present in the upstream public API.

## Current ColGenerator adaptation

Added `colgen::dff::parse_dff_chunks` and `colgen::dff::decode_geometry` under `native-engine`.

- Reads 12-byte RenderWare chunk headers explicitly as little-endian fields.
- Checks each payload against the enclosing chunk boundary before calculating its end offset.
- Recurses only into known RenderWare container chunk types; STRUCT and unknown chunks remain opaque leaves.
- Retains unknown chunk IDs and absolute offsets so later decoders can inspect supported extensions without losing source positions.
- Enforces configurable file-size, chunk-count, and nesting-depth limits.
- Requires exactly one top-level CLUMP for a DFF parse result.
- Returns structured errors and offsets; never exits the process.
- Is registered as `colgen_dff` and has dedicated CTest executables.

### Geometry STRUCT and BinMesh adaptation

The current decoder supports non-native RenderWare Geometry STRUCT payloads:

- Reads flags, UV-set metadata, native flag, triangle count, vertex count, and morph-target count.
- Applies checked arithmetic and explicit caps before vector allocation.
- Decodes prelight RGBA bytes, UV pairs, RenderWare triangle records (`vertex2`, `vertex1`, `material`, `vertex3`), morph-target bounding spheres, position arrays, and normal arrays.
- Converts STRUCT triangle vertex ordering into a consistent `(vertex1, vertex2, vertex3)` representation while retaining the material index.
- Decodes the BinMesh plugin header, per-split index count and material index, and each split's index array in the on-disk interleaved order.
- Supports 32-bit non-native BinMesh indices and 16-bit native BinMesh index arrays when those arrays are present, validates every decoded index against `vertexCount`, preserves split/material boundaries and declared split counts, and expands triangle-list or triangle-strip splits into explicit triangles. Degenerate strip triangles are skipped.
- For native geometry with omitted BinMesh index arrays, retains split counts/material IDs but reports the native vertex payload as unsupported. When native BinMesh indices are present, those indices are decoded before returning the explicit unsupported-native-vertex status.
- Rejects malformed lengths, unsupported face types, count mismatches, non-finite floats, and resource-limit violations.

Native geometry is explicitly rejected with `UnsupportedNativeGeometry`; the current decoder does not pretend that OGL, PS2, or Xbox payloads are standard vertex arrays. The 16-bit native BinMesh index path is covered by a synthetic CTest fixture; this does not establish that all GTA SA platform-native vertex payloads are supported.

## Explicit non-claims

This stage now includes a bounded chunk-tree parser, non-native Geometry STRUCT/BinMesh decoding, and a typed DFF document relationship layer for FrameList, GeometryList, MaterialList, and Atomic references. It is still not a complete DFF decoder: frame extension payloads, full texture/material semantics, skin data, platform-native OGL/PS2/Xbox vertex payloads, and Android SAF-to-JNI import are not implemented. Synthetic fixtures validate parser contracts only. No GTA SA DFF compatibility claim should be made until provenance-recorded real files from the intended game/platform are decoded and their extracted geometry is checked against the native engine.

## Next adaptation sequence

1. Add byte-buffer/stream input and SAF-to-native bridge without requiring a persistent user-visible filesystem path.
2. Resolve FrameList, GeometryList, Atomic, and Material references into a typed DFF document model and validate material indices against it.
3. Adapt native geometry plugins by platform, starting only with a platform for which verified fixtures exist.
4. Map validated morph-target positions and BinMesh triangles into `CanonicalGeometry` and run reconstruction/structural analysis.
5. Add provenance-recorded real DFF fixtures, malformed-file tests, sanitizer runs, and Android ARM64 device tests.

## Licensing and provenance

The supplied rwparser archive contains an Apache-2.0 license. This commit does not copy its parser implementation; it records the audit and adds a separately authored bounded chunk reader. Before importing upstream source files, preserve required notices and verify the licenses of all transitive components, especially the missing `dff_converter` submodule and the `rwtools` code referenced by the upstream README.


## DFF document relationship model

Added `decode_dff_document` as the typed layer above chunk traversal. It decodes FrameList basis vectors, positions, parent indices and flags; validates parent ranges and hierarchy cycles; verifies GeometryList counts against actual GEOMETRY children; resolves each Geometry MaterialList slot using the RenderWare `-1` new-material marker and backward references; and validates triangle/BinMesh material slots. Atomic records are decoded and their frameIndex/geometryIndex references are checked against the resolved arrays. Native geometry with the explicit `UnsupportedNativeGeometry` result is retained as a geometry record with its status, so document relationships can still be validated without claiming native vertex support.

Synthetic CTest coverage exercises frame transforms/parent linkage, GeometryList, material-slot reuse, Atomic references, hierarchy-cycle rejection, and out-of-range Atomic frame references. These fixtures validate the internal model contract only; they are not evidence of compatibility with an unverified game asset. Frame extension payloads, lights/cameras, texture dictionaries and full texture/material plugin semantics remain outside this stage.


### Material slot binding and canonical definitions

The document model now preserves two distinct identities for each Geometry MaterialList entry: the RenderWare slot index used by geometry primitives, and the canonical material-definition index created by a `-1` entry. A non-negative MaterialList reference must point to an already defined slot; direct and chained references resolve to the same canonical definition instead of creating duplicate material identities.

Each GeometryDocument retains the slot-ordered `materials` view and additionally exposes `material_definitions`, `material_definition_for_slot`, and explicit binding arrays for STRUCT triangles, BinMesh splits, and expanded BinMesh triangles. A binding records both the original slot and canonical definition. This keeps per-split material assignment intact while making shared material identity explicit.

Document validation rejects references to future or nonexistent MaterialList slots and rejects STRUCT triangle, BinMesh split, or expanded BinMesh triangle material indices outside the resolved slot table. Synthetic fixtures cover a new material followed by direct and chained references, successful STRUCT/BinMesh binding, invalid MaterialList references, and out-of-range STRUCT and BinMesh material indices. This verifies the internal contract, not target-game asset compatibility.


## Stage 1 verification update (2026-12-26)

The DFF parser validation workflow now builds the complete native engine and runs all registered CTest tests, followed by a separate ASan/UBSan build and execution of the three DFF parser/document-model test targets.

Verified workflow run for the current Stage 1 branch head:

- Run: https://github.com/haluluis3-sketch/ColGenerator/actions/runs/51876401737
- Complete native-engine CTest: 8/8 passed.
- DFF parser/document-model ASan + UBSan CTest: 3/3 passed.
- All native-engine targets compiled successfully.

These results establish host-side regression and sanitizer status for the current synthetic test corpus. They do not establish compatibility with GTA San Andreas assets: repository inventory found no real DFF fixture. The fixture intake requirements are recorded in `native-engine/tests/fixtures/dff/README.md`.

Stage 1 therefore remains **in progress**. The next acceptance gate is to obtain a legally usable, provenance-recorded DFF from the intended GTA SA target, record its SHA-256 and chunk inventory, and compare decoded geometry/material/topology against an independent reference. Do not promote the parser to target-game verified based on synthetic tests or host CI alone.
