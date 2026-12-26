# Geometry Lifecycle (M1)

## Purpose

M1 establishes the data and provenance contract used by later geometry-processing stages. It does not decode DFF files, resolve transforms, repair topology, classify surfaces, optimize meshes, or generate COL output.

## Three representations

- \`SourceGeometry\` owns a \`shared_ptr<const CanonicalGeometry>\`. Its geometry and identity are read-only; assignment and move operations are disabled so a source object cannot be silently replaced or left in a moved-from state.
- \`WorkingGeometry\` is the mutable processing copy. It carries the source ID, content fingerprint, revision ID, coordinate space, transform state, operation history, and latest validation summary. Mutations must be committed through \`append_operation\`.
- \`CollisionGeometry\` is an immutable snapshot. It carries the final geometry, source ID, working revision, coordinate/transform state, validation status, and a copy of the complete operation history.

## Fingerprints and source identity

\`compute_sha256_hex\` implements SHA-256 over arbitrary source bytes. It is used to compute a raw DFF digest at intake. The function is tested against the standard empty-input and \`abc\` vectors.

\`compute_geometry_fingerprint\` computes SHA-256 over a deterministic, field-ordered serialization of every field in \`CanonicalGeometry\`: model identity and kind, validation metadata, vertices, normals, triangle indices, the complete material/component arrays (including unexpected trailing entries), frame transforms, atomics, materials, bounds, topology/openings, geometric facts, functional inferences, and traceability.

The geometry fingerprint identifies decoded geometry state; it is not the raw DFF file digest. \`SourceDescriptor::source_content_sha256\` is optional, but when supplied must be exactly 64 hexadecimal characters. The intake layer is responsible for computing it from the original DFF bytes and supplying the verified result. The lifecycle factory validates digest syntax, not the truth of a caller-supplied digest.

The source ID is SHA-256 over the geometry fingerprint plus source descriptor fields. Revision IDs include the sequence number, geometry fingerprint, coordinate space, and transform state. Operation IDs include source identity, operation kind/name, canonical JSON parameters, input/output fingerprints, processing-state transition, and validation summary.

## Operation contract

\`append_operation\`:
1. Validates the operation kind, operation-name length, JSON object syntax, and parameter size.
2. Recomputes the current geometry fingerprint and verifies the existing revision chain.
3. Requires the supplied validation summary to match the output geometry's validation metadata.
4. Builds a deterministic operation record and reserves history storage before committing.
5. Commits the geometry, fingerprint, revision, validation summary, coordinate space, transform state, and history record together.

Parameter JSON must be syntactically valid and must be serialized deterministically by the caller. This parser does not reorder object keys or normalize numeric formatting; callers must use a canonical serializer if semantically equivalent parameter objects must produce identical operation IDs.

The history is an integrity/provenance chain, not a cryptographic signature or tamper-proof audit log. A process with write access to the entire in-memory object can reconstruct the chain.

## Finalization gate

\`make_collision_geometry\` refuses finalization unless:
- The current geometry fingerprint matches the stored fingerprint.
- The complete operation/revision/state chain is internally consistent.
- The geometry is in \`ModelLocal\` space and its transform state is \`Applied\` or \`MirroredApplied\`.
- The final history entry is a validation operation whose input and output fingerprints equal the current geometry fingerprint.
- The requested validation status and level match both the geometry metadata and final validation record.
- The status is \`Valid\`, \`ValidWithWarnings\`, or \`EngineVerified\`.

This gate does not replace the actual geometric validator. A validation operation must only be appended after the corresponding validator has really run and produced its diagnostic summary.

## Explicit limitations / next milestone

- M1 is not yet connected to the DFF intake/pipeline. M2 will adapt decoded DFF geometry into \`SourceGeometry\` and compute the raw-file SHA-256 during intake.
- Coordinate and transform state are recorded but not calculated by M1. M4/M5 own those algorithms.
- Canonical JSON ordering is a caller contract; M1 validates JSON syntax only.
- The in-memory operation chain is not a persistent audit database.
- COL serialization and GTA SA runtime compatibility remain separate validation stages.
