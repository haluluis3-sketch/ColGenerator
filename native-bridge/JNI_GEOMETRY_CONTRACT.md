# JNI Geometry Contract v0.2.0

This document defines the Android/JNI boundary for the native geometry analysis path.

## Operation

Kotlin entry point:

`NativeEngineBridge.analyzeGeometry(modelName, verticesXyz, triangleIndices)`

JNI entry point:

`NativeEngineBridge_nativeAnalyzeGeometry`

The native operation executes the production engine pipeline:

1. Construct a `CanonicalGeometry` with `StandardGeometry` kind.
2. Run `colgen::geom::reconstruct_geometry`.
3. If reconstruction succeeds, run `colgen::spatial::analyze_structural_geometry`.
4. Return reconstruction, topology, bounds, protected-opening, and diagnostic metadata.

This is a real geometry-engine operation. It does not parse a COL/DFF file and does not claim GTA SA runtime compatibility.

## Input contract

- `modelName` must be non-blank.
- `verticesXyz` is a flat `DoubleArray` of XYZ triples.
- `triangleIndices` is a flat `IntArray` of index triples.
- Both array lengths must be divisible by three.
- Negative indices are rejected at the JNI boundary.
- Positive out-of-range indices are reported by geometry reconstruction; they are not silently clamped.
- Coordinate finiteness is validated by the native reconstruction engine.
- Safety limits: at most 1,000,000 vertices and 2,000,000 triangles.
- Empty or otherwise non-reconstructable meshes return an invalid analysis summary; malformed array shape and unsafe input return an error.

## Result schema

The native function returns exactly 27 doubles. Schema version is field 0 and must equal 1. Kotlin validates the array length, schema version, integer fields, enum ranges, boolean flags, finite bounds, and clearance consistency before exposing a typed result.

| Index | Field | Meaning |
|---:|---|---|
| 0 | schemaVersion | Result schema, currently 1 |
| 1 | inputVertexCount | Number of input XYZ triples |
| 2 | inputTriangleCount | Number of input index triples |
| 3 | cleanVertexCount | Vertices after duplicate consolidation |
| 4 | validTriangleCount | Triangles retained by reconstruction |
| 5 | invalidIndexTriangleCount | Triangles with out-of-range indices |
| 6 | degenerateTriangleCount | Repeated-index triangles removed |
| 7 | zeroAreaTriangleCount | Zero-area triangles removed |
| 8 | duplicateVertexCount | Duplicate vertices consolidated |
| 9 | boundaryEdgeCount | Open boundary edges |
| 10 | nonManifoldEdgeCount | Edges used by more than two faces |
| 11 | connectedComponentCount | Reconstructed connected components |
| 12 | protectedOpeningCount | Negative-space opening candidates |
| 13 | validationStatusCode | Reconstruction `ValidationStatus` |
| 14 | validationLevelCode | Reconstruction `ValidationLevel` |
| 15 | structuralAnalysisOk | 1 only when reconstruction and structural analysis succeed |
| 16 | structuralStatusCode | Structural-analysis `ValidationStatus` |
| 17 | boundsValid | 1 when AABB fields are valid |
| 18–23 | bounds | minX, minY, minZ, maxX, maxY, maxZ |
| 24 | minOpeningClearance | Minimum candidate clearance, or -1 when no candidate exists |
| 25 | maxOpeningClearance | Maximum candidate clearance, or -1 when no candidate exists |
| 26 | diagnosticErrorCount | Reconstruction plus structural diagnostic errors |

### Enum values

`ValidationStatus`:

- 0 = Valid
- 1 = ValidWithWarnings
- 2 = Invalid
- 3 = Unsupported
- 4 = EngineVerified

`ValidationLevel`:

- 1 = L1_BinaryIntegrity
- 2 = L2_GeometricIntegrity
- 3 = L3_StructuralPreservation
- 4 = L4_NumericalAccuracy
- 5 = L5_RuntimeCompatibility

`EngineVerified` is an enum value, not a status granted by this JNI operation. The operation reports only the engine's actual validation status.

## Error behavior

- Kotlin returns `Result.failure(IllegalArgumentException)` for blank names, malformed triples, negative indices, and inputs exceeding safety limits.
- Native JNI independently rejects null arguments, malformed triples, negative indices, and inputs exceeding native safety limits.
- Positive out-of-range indices are preserved as an engine diagnostic and cause reconstruction to report invalid geometry.
- Native allocation failure is translated to `OutOfMemoryError`.
- Unexpected native exceptions are translated to `IllegalStateException`.
- Kotlin rejects malformed or unsupported result schemas instead of reading unchecked offsets.

## Verification fixture

The Android instrumentation and AArch64 Linux/JVM host tests submit the same triangulated rectangular doorway fixture. Expected behavior:

- 8 input vertices and 8 input triangles.
- 8 valid reconstructed triangles.
- 1 connected component.
- 1 protected opening candidate.
- Structural analysis succeeds.
- AABB and opening clearance match the fixture's known dimensions.

The host test validates AArch64 JNI calling convention and engine linkage. Android instrumentation validates the Android runtime path. Neither alone proves Android ARM64 device compatibility or GTA SA file-format compatibility.
