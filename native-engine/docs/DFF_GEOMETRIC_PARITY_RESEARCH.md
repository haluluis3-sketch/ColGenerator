# DFF Geometric Parity — Research and Verification Contract

## Purpose

This note records external implementation references relevant to ColGenerator's DFF intake and defines what "geometric parity" means for this project. Community implementations are useful independent cross-checks, but none is treated as a complete normative RenderWare specification.

## Relevant implementations and references

1. **DragonFF — DFF parser and importer**
   - Parser: https://github.com/Parik27/DragonFF/blob/master/gtaLib/dff.py
   - Importer: https://github.com/Parik27/DragonFF/blob/master/ops/dff_importer.py
   - Exporter: https://github.com/Parik27/DragonFF/blob/master/ops/dff_exporter.py
   - Useful cross-checks: Geometry STRUCT field order, morph target attributes, MaterialList aliases, BinMesh split headers, triangle-list/strip expansion, Frame basis vectors, parent links, and Atomic-to-Geometry/Frame references.
   - Important caveat: DragonFF contains platform-specific branches and pragmatic compatibility handling. Its behavior is an implementation reference, not proof that every DFF variant follows the same layout.

2. **rwfury — independent GTA format reader/writer**
   - Repository: https://github.com/Hancapo/rwfury
   - Package: https://pypi.org/project/rwfury/
   - Useful cross-checks: DFF/TXD parsing and writing, BinMesh, Skin/HAnim, embedded collision, and COL1/COL2/COL3 read/write. It can serve as an independent oracle for supported files, provided the exact version and source hash are recorded.
   - Important caveat: A second parser agreeing with ColGenerator increases confidence but does not prove correctness if both implementations share the same interpretation or bug.

3. **TsyVM SA SDK**
   - Repository: https://github.com/TsyVM/sa-sdk
   - Useful cross-checks: RenderWare chunk-stream traversal and GTA SA COL archive/model structures in a C++ implementation. This is particularly useful for checking chunk boundaries and output-format readback independently of ColGenerator's own codec.

4. **GTA Wiki — Collision File**
   - Reference: https://thegta.wiki/wiki/collision-file/
   - Useful cross-checks: COL1/COL2/COL3 feature differences, compressed mesh representation, face groups, and COL3 shadow-mesh support.
   - Engineering implication: DFF source float coordinates and COL2/COL3 serialized coordinates are not expected to be byte-identical. The comparison must account for target-format quantization and bounds-derived scaling.

5. **Multi Theft Auto — Collision authoring guidance**
   - Reference: https://forum.multitheftauto.com/topic/119808-collisions/
   - Useful cross-checks: practical collision-mesh constraints and reports of invisible collision behavior associated with problematic topology.
   - Caveat: These are practical authoring observations for the MTA ecosystem, not a substitute for GTA SA engine source or a universal file-format specification.

## Geometric parity levels

### P0 — Source provenance

- SHA-256 and byte count are computed from the exact DFF byte span.
- CLUMP version/root offset and every Geometry chunk-header offset are preserved and compared with the original chunk tree.
- All offsets are bounded and must not silently wrap when projected into 32-bit source metadata.

### P1 — Decoded attribute parity

- Every position and present normal component must match the decoded float32 value exactly after lossless float32-to-float64 promotion.
- Missing normals remain explicitly absent; aligned zero placeholders must never be interpreted as source normals.
- UV coordinates and prelight RGBA bytes must match in source order.
- Morph-target count, sphere metadata, Geometry flags, and attribute-presence flags must match.
- Frame basis/translation components retain their exact float32 bit patterns, including signed zero and non-finite diagnostic payloads.

### P2 — Topology and material-reference parity

- Preserve STRUCT triangles and BinMesh-expanded triangles separately; do not assume they are identical.
- Preserve original per-triangle vertex order, MaterialList slot, Geometry-local material definition, and source-wide material identity as distinct values.
- Preserve BinMesh face type, split boundaries, declared counts, material references, and raw index stream.
- When BinMesh contains actual indices, it is a candidate selected render topology; its presence alone is not enough if the index payload is absent.
- Validate every index against its owning Geometry's local vertex range before rebasing into a concatenated source array.

### P3 — Scene-graph transform parity

- Preserve FrameList local transforms, parent indices, flags, and Atomic references without transforming immutable source vertices.
- Separately test world-transform composition through parent chains, repeated Atomics instancing one Geometry, non-uniform scale, rotation, and mirrored transforms.
- Compare expected transformed coordinates and winding changes against independent calculations. Singular or non-finite transforms must fail explicitly.
- Do not infer correctness from a translated AABB alone; compare representative vertices and triangle orientation.

### P4 — COL serialization parity

- Read the generated COL3 back through an independent parser (for example rwfury or SA SDK) and compare model identity, bounds, vertices, faces, face groups, and surface fields.
- Quantized COL coordinates must be compared using a tolerance derived from the actual COL encoding and model bounds, not an arbitrary global epsilon.
- Confirm the target game/runtime separately. A successful COL parser round-trip is not proof of in-game collision behavior.

## Current ColGenerator status

- M1 immutable source lifecycle and DFF-to-SourceGeometry projection are implemented.
- Runtime projection checks cover decoded Frames, Geometry attributes, materials/slot aliases, both topology streams, BinMesh splits/index data, and Atomics.
- The intake now also checks CLUMP provenance and every Geometry chunk offset against the original chunk tree.
- Regression tests cover synthetic multi-Geometry/multi-Atomic data, material-slot aliases, different STRUCT/BinMesh topology, missing normals, and raw Frame bits.
- Android device smoke evidence exists for one user-tested DFF and COL3 export. The report does not include the input SHA-256 or APK commit identity, so it is not yet a reproducible corpus fixture.
- A synthetic P3 regression now exercises a two-level Frame hierarchy with parent rotation and child translation, checking the resulting COL3 bounds. Non-uniform-scale and mirrored-winding fixtures, plus broader real-file transform parity, remain open.
- P4 independent-parser comparison on hash-pinned real GTA SA DFF/COL fixtures remains open.

## Real fixture observation: barrio3b_lae.dff

A user-supplied copy was inspected on 2026-12-26. Its external download URL/original archive provenance was not supplied, so this record identifies the exact tested bytes but does not claim an independently verified upstream origin.

- Filename: `barrio3b_lae.dff`
- Byte size: 83,478
- SHA-256: `2f85548bf5cc02153fb1cb472963a1f8a67bb6cf22c49f1972a53d4136cd5396`
- Root: one CLUMP at offset 0; RenderWare library ID `0x1803FFFF`, normalized version `0x36003`.
- CLUMP STRUCT: 1 Atomic, 2 Lights, 0 Cameras.
- FrameList: 3 Frames. Frame 0 is finite and is used by the Atomic. Frames 1 and 2 contain non-finite translation components and are referenced by the two Light attachments; those frames are not part of this Atomic's collision transform chain.
- GeometryList: one non-native Geometry at chunk-header offset 358.
- Geometry STRUCT: flags `0x002E`, one UV set, 1,682 vertices, 1,678 STRUCT triangles, one morph target. Prelight RGBA is present. Morph target positions are present; morph target normals are absent.
- BinMesh: triangle-list face type, 10 material splits, 5,034 indices (1,678 triangles), all indices in range 0..1,681. Every vertex is referenced.
- BinMesh and STRUCT topology contain the same 1,678 oriented triangles as a multiset; the BinMesh order is material-split order, so only 44 triangles match at the same sequence position. No zero-area triangles were observed in the source-coordinate check using a 1e-12 area threshold.
- Source-coordinate AABB: min `(-7.27024841, -4.30705261, -2.74939728)`, max `(7.28001404, 4.42291451, 2.75562382)`.
- MaterialList has 10 new material definitions. STRUCT triangle material fields are all zero, while BinMesh splits reference material slots 0 through 9; collision material binding must therefore use the selected BinMesh split bindings rather than assume STRUCT triangle material values describe the split topology.
- Geometry Extension children include BinMesh (1294 / `0x50E`), Breakable Model (39056125), Extra Vert Color (39056121), and 2d Effect (39056120). The latter three are currently opaque to the canonical Geometry projection. Their presence is a concrete M2 coverage gap: preserve an explicit opaque-plugin inventory (ID, source offset, payload length and digest) or document a deliberate unsupported/ignored policy before claiming full source-metadata parity.

The plugin payload digests were measured independently from the uploaded bytes (12-byte chunk headers excluded):
| Plugin | Header offset | Payload bytes | Payload SHA-256 |
|---|---:|---:|---|
| BinMesh (`0x50E`) | 56046 | 20228 | `c28600da9d9fef44832d2a1680cb9f1a91359112b49a98a2726a1869e9e95c91` |
| Breakable Model | 76286 | 4 | `df3f619804a92fdb4057192dc43dd748ea778adc52bc498ce80524c014b81119` |
| Extra Vert Color | 76302 | 6732 | `7e1fbfad41c3bd1b3e8a945e9adc74dfade42b5957acd988d7f76b4b8b871a5c` |
| 2d Effect | 83046 | 204 | `281c8a589acd36d54a461f0704717051405c2ff90f6f6834e41307422627e6f1` |

A machine-readable record is stored at `native-engine/tests/fixtures/barrio3b_lae.manifest.json`. The original binary is intentionally not redistributed in the repository; its SHA-256 and the per-plugin payload digests pin the exact supplied sample.

These observations were measured directly from the supplied bytes with an independent bounded chunk/field inspection. They are not yet a claim that ColGenerator's current parser was executed against this uploaded byte array in CI. The user's earlier Android diagnostic reports successful processing of a file with this name and the expected 1,682/1,678 counts, but it did not record the input hash or APK commit, so it cannot be cryptographically tied to this exact upload.

## Important semantic boundary

RenderWare MaterialList indices are render-material references, not GTA SA physical collision surface IDs. The collision surface byte must come from an explicit, documented mapping or a deliberate default policy. A material's ordinal, texture name, or diffuse color must not be silently treated as a physical surface classification.

## Fixture policy

Every real-world regression fixture should record:
- original filename and source URL/collection;
- SHA-256 of the exact bytes tested;
- RenderWare library/version identifier;
- parser result and expected Geometry/Atomic/vertex/triangle counts;
- independently observed topology/material-slot facts;
- whether the fixture is standard, native, skinned, or contains unsupported plugins;
- expected unsupported behavior where applicable.

Do not mark M2 final based only on synthetic fixtures or a successful single-device export.