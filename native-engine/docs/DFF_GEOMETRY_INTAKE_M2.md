# M2 — DFF Geometry Intake Integration

## Contract

`intake_dff_geometry` is the single intake adapter from the bounded RenderWare chunk parser and DFF document decoder into the M1 `SourceGeometry` lifecycle.

- The source file SHA-256 is computed over the exact input byte span. The descriptor also records the exact byte count and source name.
- `GeometryRef` records every GeometryList index, source chunk offset, vertex range, triangle range, source flags, morph-target sphere, UV-set range, and prelight-color byte range.
- `AtomicRef` records every Atomic index and its exact FrameList and GeometryList references. Repeated Atomics that reuse one Geometry remain distinct.
- `FrameNode` retains frame indices, parent indices, and local matrices. World transforms are deliberately not applied during intake; M1 starts in RenderWare Geometry-local coordinates.
- Positions, per-Geometry optional normals (with explicit presence metadata), UV sets, prelight colors, morph-target bounding spheres, selected collision topology, and source-wide material-definition identities are copied into the immutable canonical source snapshot. For geometries without normals, the aligned normal range is zero-filled and `GeometryRef.has_normals` remains false. No welding, repair, simplification, quantization, or other mesh optimization occurs.
- The decoded DFF document is retained in the intake result so consumers and regression tests can compare the canonical collision projection with the exact decoder output.

## Collision topology selection

For each Geometry, BinMesh triangles are authoritative when a BinMesh index payload exists; otherwise STRUCT triangles are selected. Indices are rebased only to address the concatenated immutable SourceGeometry vertex array. The per-Geometry range records the original source-local ownership. Material definitions are rebased into a source-wide identity space so two Geometry objects may independently define material slot zero without aliasing.

## Pipeline integration

`generate_col_from_dff` now obtains the M1 source snapshot first. Atomic collision preparation reads vertex positions, triangle indices, and material identities from `SourceGeometry`, then applies the Atomic frame hierarchy exactly once to the working collision input. It checks every GeometryRef range before reading the immutable arrays.

## Verification

`ColgenDffGeometryIntakeTests` builds a synthetic DFF with two Geometry objects and two Atomics referencing different Geometry objects. It verifies:
- exact SHA-256 and byte count of the original DFF byte span;
- Geometry indices and non-overlapping vertex/triangle ranges;
- Atomic indices and Geometry/Frame references;
- parser-decoded vertex values and BinMesh triangle indices;
- retained local frame translation without transforming source vertices;
- malformed input fails closed.

The test is part of native CTest and the DFF parser validation workflow.

## Explicit limits

The adapter currently accepts non-native, non-skinned Geometry with exactly one complete position-bearing morph target. Native OGL/PS2/Xbox geometry and Skin remain unsupported. The canonical source view is collision-oriented; the retained decoded document remains the authoritative place for decoder structures not represented in the generic canonical schema. This milestone does not claim complete native-format coverage or GTA runtime validation.
