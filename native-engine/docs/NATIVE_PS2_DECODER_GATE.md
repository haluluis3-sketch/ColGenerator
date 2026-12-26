# Native PS2 geometry decoder: evidence and fixture gate

## Decision

Native PS2 geometry must use a decoder independent from Native OGL and from the non-native Geometry STRUCT decoder. Do not route PS2 payload bytes through the OGL descriptor-table decoder. Keep native PS2 vertex decoding unsupported/fail-closed until a real target fixture verifies the payload structure and decoded output.

The current evidence is an audited upstream implementation, not proof that every GTA San Andreas PS2 DFF variant follows one identical layout. No provenance-recorded PS2 DFF fixture is currently present in this repository.

## Source evidence reviewed

Audited source snapshot:

- Repository: `Lime-blur/rwparser`
- Commit: `616e98cebd069de0633fc3737ee56a2add5258c8`
- File: `rwparser/src/main/cpp/renderware/ps2native.cpp`
- Dispatch: `rwparser/src/main/cpp/renderware/dffread.cpp`
- Platform declaration: `rwparser/src/main/cpp/renderware/renderware.h`

The dispatch path calls `readPs2NativeData` for a Native Data PLG containing a nested STRUCT/platform signature that identifies PS2. The source declares `PLATFORM_PS2 = 4` (and separately `PLATFORM_PS2FOURCC = 0x00325350`). The actual fixture must establish which signature is present in the target DFF; do not conflate the numeric platform ID with the FourCC variant.

## Candidate PS2 payload structure

The inspected implementation indicates a split-oriented stream rather than OGL's attribute descriptor table:

1. A nested STRUCT chunk and platform marker are checked before PS2 decoding.
2. The decoder iterates the previously parsed BinMesh splits.
3. Each split begins with a 32-bit split payload size and a 32-bit field skipped by the audited implementation.
4. The split payload contains 16-byte command/tag records. The implementation examines command bytes and 32-bit words to identify data sections and attribute types.
5. Attribute data blocks are located relative to the split's block start using a command-provided 16-byte-unit offset.
6. The decoder interprets recognized PS2 data type codes and reads vertex, UV, color, normal, and skin data. Some blocks require 16-byte alignment/padding.
7. Position records may be float3 or signed-short4 encodings. UV records may be float2 or signed-short pairs. Normal records may be signed bytes. Color and skin-weight encodings have separate layouts.
8. Position/vertex records generate split-local indices. The audited source also handles strip-related overlapping/restart behavior in a separate cleanup path.

This is only a candidate behavioral map. It is not a complete formal specification of PS2 DMA/VIF/GIF packet semantics. In particular, command tags, data offsets, split boundaries, padding, and strip restart handling must be independently verified against fixture bytes before implementation.

## Observed legacy implementation risks

The audited reference is useful for format discovery but must not be ported literally:

- It uses a static global vertex index, which is not safe for concurrent or re-entrant decoding.
- It uses stream seeking and reads without a bounded payload abstraction or consistent short-read/error propagation.
- Several offsets and sizes are derived from stream positions and command fields without checked arithmetic.
- It dispatches data types with hard-coded masks and type constants; unknown types are logged and skipped rather than producing a strict structured failure.
- It mutates output vectors while parsing, so malformed input could leave partially populated geometry.
- Alignment and padding calculations depend on decoded record sizes and require overflow-safe bounded equivalents.
- Strip overlap removal resizes output arrays based on assumed counts; the port must prove these ranges before modifying data.
- It derives position scale from a prelight flag and uses fixed UV/normal scales. These conversion rules must be verified for the target fixture family rather than generalized to every PS2 DFF.

ColGenerator must use bounded byte spans, checked arithmetic, local decoder state, explicit errors, and transactional output (no partially successful geometry result).

## Required decoder boundary

The future PS2 module should have its own API and result/error type, for example:

- `native_ps2_decoder.hpp`
- `native_ps2_decoder.cpp`
- `test_native_ps2_decoder.cpp`

The decoder should receive:
- a bounded Native Data PLG / nested STRUCT payload span;
- validated Geometry STRUCT metadata, including vertex count and geometry flags;
- validated BinMesh split metadata, preserving split material slots and primitive type;
- explicit platform/dispatch classification.

It should return decoded PS2 vertex attributes and topology separately. It must not alter the existing OGL or non-native decoder behavior. Skin weights, bone indices, and inverse matrices must remain skeletal metadata and must not be treated as collision surface geometry.

## Validation requirements

Before accepting any PS2 split or attribute block:

- Validate the nested chunk type, platform signature, and exact payload boundaries.
- Validate split count against BinMesh metadata and configured limits.
- Validate each split size and skipped/header fields against the fixture-derived contract.
- Parse command/tag records only when the complete 16-byte record is available.
- Validate every command-provided offset in 16-byte units using checked multiplication and ensure its target remains inside the current split payload.
- Validate all data block sizes, record counts, and padding/alignment bytes before reading or seeking.
- Validate supported data type codes, record component counts, and per-split vertex counts. Reject unknown required position/topology encodings; do not silently continue with incomplete geometry.
- Use checked arithmetic for `count * recordSize`, offset calculations, output allocation sizes, and alignment rounding.
- Validate decoded positions and UVs for finite values and plausible numeric ranges without silently clamping.
- Verify integer-to-float scales from fixture-derived expected values, including signed-short edge cases.
- Validate generated indices against decoded vertex count and preserve split boundaries/material association.
- Define strip restart/overlap behavior explicitly and test it against known expected triangles.
- Reject truncated records, malformed command sequences, duplicate/conflicting attribute blocks, impossible counts, and unexpected trailing bytes according to the verified format contract.
- Commit output only after the entire payload has passed validation.

## Fixture gate required before implementation

At minimum, obtain one real, unmodified DFF containing Native PS2 geometry from the intended PS2 game/build target. Record:

1. Game/platform/build context and asset identity.
2. Acquisition/source description and permission to use the fixture for testing.
3. File size and SHA-256.
4. Chunk-tree offsets and lengths for Geometry STRUCT, BinMesh, Native Data PLG, nested STRUCT, and each split.
5. Raw hex or binary captures of split headers, representative 16-byte command records, and each attribute data block.
6. Independently checked expected positions, UVs, normals/colors where present, and final triangle topology. Record the independent tool and version used.
7. At least one additional fixture if possible, ideally covering a different combination of geometry flags, multiple BinMesh splits, and strip/list topology.

Do not commit copyrighted game assets. Use a legally distributable minimal sample or a controlled local fixture path with provenance and hash metadata. A synthetic fixture can test bounds and error handling, but it cannot establish compatibility with actual PS2 assets.

## Required tests

Positive tests must cover every PS2 encoding actually observed in the fixture, including relevant position, UV, normal, color, skin metadata, split, and topology paths. Negative tests must cover:

- wrong/missing platform marker and incorrect nested chunk type;
- truncated nested chunk, split header, command record, and attribute block;
- split-size overflow and command offset overflow;
- offsets targeting outside the split or overlapping invalid regions;
- unsupported data type and malformed command sequence;
- invalid vertex counts and allocation limits;
- invalid padding/alignment boundaries;
- invalid generated indices and strip restart/overlap edge cases;
- non-finite float payload values;
- truncated or inconsistent skin metadata.

Run host CTest plus ASan/UBSan (or the repository's supported sanitizer configuration). Android ARM64 runtime validation remains a separate gate.

## Status

Current status: **PS2 source path audited; candidate split/command/data-block structure documented; Native PS2 vertex decoding remains unsupported and unverified.** Do not mark PS2 support complete until fixture-derived tests, host validation, and target runtime validation pass.

## References

- PS2 decoder source: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/ps2native.cpp
- Native Data PLG dispatch: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/dffread.cpp
- Platform declarations: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/renderware.h
