# DFF geometry integration into CanonicalGeometry

## Purpose

Define a strict boundary between validated DFF decoding and ColGenerator's canonical geometry/reconstruction engine. A successful binary parse is not, by itself, permission to publish geometry to the collision pipeline.

This document records the current integration contract and blockers. It does not claim that native OGL, PS2, or Xbox decoding is implemented.

## Current repository state

The DFF document model currently exposes:

- Geometry STRUCT/BinMesh metadata and decoded topology;
- MaterialList slots and canonical material-definition identities;
- STRUCT triangle, BinMesh split, and expanded BinMesh triangle material bindings;
- Frame local transforms, parent indices, GeometryList entries, and Atomic references.

The current `GeometryData` does not expose a canonical vertex-position array or a unified normal array. Non-native vertex positions are held in morph-target records. Native vertex payloads remain unsupported. The document model also stores local frame transforms only; it does not yet calculate hierarchy world transforms.

The reconstruction engine accepts `CanonicalGeometry`, but its current reconstruction pass explicitly accepts only `GeometryKind::StandardGeometry`. It rejects other kinds, including `NativeGeometry`. Therefore a direct call from the current DFF document model into `reconstruct_geometry` would either lack required positions or be rejected by the geometry-kind gate.

## Required pipeline

The intended pipeline is:

1. **Chunk integrity:** parse the DFF chunk tree with bounded offsets and lengths.
2. **Document integrity:** resolve FrameList, GeometryList, MaterialList, and Atomic references.
3. **Platform dispatch:** classify each Geometry's Native Data PLG from its verified nested STRUCT/platform signature. Never infer Xbox/OGL/PS2 from a failed decoder or from a generic fallback.
4. **Platform decoding:** decode into a platform-neutral intermediate geometry result. Positions, normals, topology, split boundaries, material slots, and source offsets remain explicit. Skin data remains separate.
5. **Intermediate validation:** validate finite coordinates, count limits, index ranges, triangle degeneracy policy, split/material association, and completeness. The output is committed only if the entire geometry passes.
6. **Canonical adapter:** map the validated intermediate result to `CanonicalGeometry`, preserving source traceability and material/component associations.
7. **Canonical reconstruction:** run `reconstruct_geometry` and retain its diagnostics and counters. Invalid or unsupported results must not be serialized as collision.
8. **Collision generation:** only validated canonical geometry may proceed to COL generation; runtime compatibility remains a separate validation level.

## Canonical adapter contract

The adapter should be a dedicated module rather than being embedded in a binary decoder or JNI entry point. Its input should be a validated, platform-neutral decoded-geometry object with:

- local-space positions and optional normals;
- explicit triangle indices;
- one material slot per triangle, resolved through the document's material-slot map;
- one component/split identifier per triangle;
- source geometry index, source Atomic references, source chunk offset, RW version, and platform classification;
- an explicit completeness/validation result.

The adapter must reject mismatched attribute counts, missing positions, incomplete topology, out-of-range indices, non-finite coordinates, and inconsistent material/component arrays. It must not synthesize missing triangles, guess winding, silently clamp coordinates, or treat UV/color/skin arrays as positions.

The canonical result should preserve deterministic source ordering until the reconstruction pass deliberately canonicalizes it. The source platform and chunk location belong in `CanonicalGeometry::traceability`. Material slots must remain stable; material-definition IDs must not be substituted for per-geometry slots without an explicit mapping.

## Transform and Atomic policy

Frame hierarchy transforms are not yet accumulated in the document model. Until that exists and is independently tested, canonical conversion must remain in geometry-local coordinates and must not claim world-space placement.

A Geometry may be referenced by multiple Atomics and/or Frames. Do not merge transformed instances into one canonical mesh implicitly. The first integration slice should produce one canonical geometry per GeometryList entry, retain all referring Atomic records, and record the unresolved instance transforms. A later instance-expansion stage may apply the full hierarchy transform exactly once after row/column convention, parent composition, and negative-determinant winding behavior are tested.

## Native geometry kind policy

The decoder's platform-specific source kind and the canonical engine's accepted surface kind are separate concepts. Do not simply relabel unverified native output as `StandardGeometry` to bypass the current reconstruction gate.

Before enabling native output, update the canonical reconstruction contract deliberately: either accept a validated static native surface as a supported input kind or introduce an explicit normalized-surface kind. Add tests proving that OGL, PS2, and Xbox intermediate outputs produce equivalent canonical results for equivalent source geometry. Skinned geometry must remain unsupported for static collision unless a separately specified bind-pose policy is implemented and validated.

## Required integration tests

Use deterministic, provenance-recorded fixtures and test the following boundaries:

- valid decoded geometry maps to exact expected canonical vertex and triangle arrays;
- source material slots and split/component IDs are preserved;
- normals and optional attributes have exact count/finite-value checks;
- missing positions, mismatched arrays, invalid indices, non-finite coordinates, and incomplete decoder output are rejected;
- multiple Atomics referencing one Geometry do not duplicate or transform vertices implicitly;
- local frame transforms are not mistaken for world transforms;
- negative-determinant transform handling is tested before any world-space conversion;
- reconstruction diagnostics, validity status, and fingerprint are stable across repeated runs;
- malformed native payloads cannot leak partially decoded geometry into the canonical adapter;
- unsupported platform or native layout remains fail-closed.

For equivalent geometry represented by multiple native platforms, compare canonical positions/topology after explicitly documented coordinate and winding normalization. Fingerprints are useful regression signals, but they are not a substitute for checking expected arrays and tolerances.

## Implementation order

1. Add a platform-neutral decoded-geometry contract and adapter tests using independently specified fixture values.
2. Add a native platform decoder only after its fixture gate is met.
3. Feed only successful decoder results into the adapter.
4. Add frame-world-transform composition and instance expansion as a separate change.
5. Enable native geometry kinds in reconstruction only after equivalence and regression tests pass.

## Current status

**DFF document metadata and material bindings exist. CanonicalGeometry and reconstruction exist. The adapter is not implemented because the current DFF model does not expose a unified decoded position/topology result, native payloads remain unsupported, frame world transforms are absent, and reconstruction rejects NativeGeometry.** Do not mark DFF-to-CanonicalGeometry integration complete until these contracts and tests are implemented.
