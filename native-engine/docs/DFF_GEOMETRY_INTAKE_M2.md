# M2 — DFF Geometry Intake Integration

## Contract

`intake_dff_geometry` is the single adapter from the bounded RenderWare chunk parser and DFF document decoder into the immutable M1 `SourceGeometry`.

- SHA-256 is computed over the exact original DFF byte span. The source descriptor records that digest, exact byte count, source name, and normalized RenderWare library version.
- Geometry identity preserves GeometryList index, source chunk offset, local vertex range, selected collision-triangle range, STRUCT-triangle range, BinMesh-triangle range, BinMesh split range, material-definition range, MaterialList slot range, RenderWare flags, UV range, prelight byte range, morph-target sphere, and attribute-presence metadata.
- Atomic identity preserves every Atomic index, Geometry reference, Frame reference, flags, and the original reserved 32-bit field. Geometry identity also retains morph-target count/presence, BinMesh presence, and whether BinMesh indices were actually present. Multiple Atomics may reference the same Geometry without collapsing their identities.
- Frame identity preserves FrameList index, parent index, all 3x3 basis components, translation, frame flags, and the exact 12 source float32 bit patterns. This keeps signed zero and non-finite payload identity auditable; the numeric transform projection is checked alongside the retained raw bits. Frame names are deliberately left empty because the current document decoder does not yet decode the GTA Frame extension name plugin; synthetic names are not presented as source names.
- Position and normal values are copied from the one supported morph target. Missing normals are represented by aligned zero placeholders plus `GeometryRef.has_normals=false`; the absence is not interpreted as real zero-valued source normals.
- Every decoded UV set and prelight RGBA byte is copied without normalization.
- Material definitions preserve source Geometry ownership, local definition index, RenderWare flags, the original reserved word, raw textured marker, RGBA, ambient/specular/diffuse coefficients, and alpha-presence metadata. MaterialList slot aliases are retained separately as a slot-to-source-wide-definition map. Each selected triangle also keeps three distinct identities: original MaterialList slot, Geometry-local definition ordinal, and globally unique source material identity. The collision pipeline continues to use the local ordinal as its provisional surface byte; it does not mistake the global source identity for a GTA physical surface classification. The current document decoder does not decode texture/mask names or material extension plugins; those fields are not fabricated.
- Both original STRUCT triangle records and decoded BinMesh triangle records are retained with Geometry-local vertex indices, original material slots, and canonical material-definition identity.
- Original BinMesh split boundaries, face type, declared/index counts, material slot/definition, and exact index stream are retained.
- A separate selected collision topology is projected: BinMesh is authoritative when an index-bearing BinMesh payload exists; otherwise STRUCT triangles are selected. Selected indices are rebased only into the concatenated immutable source vertex array. Original source-local indices remain available in the source-topology arrays.
- The immutable SourceGeometry is the sole owner of collision-facing Frame and Atomic identity. The intake result carries only counts and a shared immutable source handle; it does not retain a second copy of decoded Geometry, Frame, or Atomic arrays.

No transforms, welding, repair, simplification, quantization, or other mesh optimization occurs during intake.

## Runtime parity gate

Before creating M1 `SourceGeometry`, intake runs a deterministic parity check between the decoded `DffDocument` and the projected canonical source:

- every Frame basis/translation component, parent, flags, and exact source float32 bit pattern;
- every Geometry's vertex, normal, UV, prelight, morph-sphere, and source-flag data;
- every Material definition, reserved/raw marker fields, and MaterialList slot alias;
- every STRUCT and BinMesh triangle, original material slot, Geometry-local material ordinal, and canonical source material identity;
- every BinMesh split and raw index;
- the selected collision topology;
- every Geometry source chunk-header offset, plus the CLUMP RenderWare version and root offset;
- every Atomic's index, Frame/Geometry reference, flags, and reserved field.

The provenance gate checks source offsets against the original chunk tree independently of the decoded document projection. Regression coverage compares every Geometry offset and all twelve Frame float32 bit patterns against the source decoder. This prevents correct-looking geometry values from masking a source-identity or offset drift.

Any mismatch returns an intake error. The M1 content fingerprint includes all of these retained source fields, so later WorkingGeometry changes cannot silently erase source identity.

## Pipeline integration

`generate_col_from_dff` obtains the immutable M1 snapshot first. It reads positions, selected triangles, canonical material identities, Frame hierarchy, and Atomic references directly from `SourceGeometry`. No parallel decoded scene model is used by the collision pipeline. Atomic hierarchy transforms are applied once during collision preparation, never during source intake. After parity succeeds, the intake releases decoded Geometry/Frame/Atomic arrays before finalizing the immutable snapshot.

## Verification

`ColgenDffGeometryIntakeTests` constructs a deterministic DFF fixture with two Geometry objects and three Atomics; the third Atomic deliberately reuses Geometry 0. It checks:

- exact source SHA-256 and byte count;
- all Geometry identities and non-overlapping ranges;
- all Atomic identities, flags, and repeated Geometry references;
- all source vertex components against independent parser/document decoding;
- normals, UV coordinates, and prelight bytes against decoder output;
- both STRUCT and BinMesh triangle streams, including a fixture where their topology differs;
- BinMesh precedence in the selected collision projection;
- BinMesh split boundaries and raw indices;
- material properties, slot aliases, and source-wide material identities;
- Frame matrix, parent, flags, and exact float32 bit patterns without transforming source vertices;
- a valid no-normal Geometry representation;
- malformed input rejection.

The test is registered in native CTest and in the DFF parser validation workflow. M1 fingerprint tests also mutate the newly retained source identity/topology fields and require a different digest.

## Explicit limits

The adapter currently accepts non-native, non-skinned Geometry with exactly one complete position-bearing morph target. Native OGL/PS2/Xbox geometry and Skin remain unsupported. Frame extension names, material texture/mask names, and material extension plugins are not decoded by the current document parser and are explicitly not claimed as preserved. Texture data is not used as a collision surface heuristic. No GTA runtime compatibility is claimed by M2.
