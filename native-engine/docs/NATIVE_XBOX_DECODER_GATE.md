# Native Xbox geometry decoder: evidence and fixture gate

## Decision

Native Xbox geometry requires an independent decoder. It must not reuse the OGL descriptor-table parser, the PS2 split-command parser, or the non-native Geometry STRUCT vertex reader. Keep Xbox native vertex decoding fail-closed until a real target fixture establishes the exact payload contract.

The source audit below is evidence of one implementation's behavior, not proof that every GTA San Andreas Xbox DFF variant uses the same layout. No provenance-recorded Xbox DFF fixture is currently available in this repository.

## Source evidence reviewed

Audited source snapshot:

- Repository: `Lime-blur/rwparser`
- Commit: `616e98cebd069de0633fc3737ee56a2add5258c8`
- Files: `rwparser/src/main/cpp/renderware/xboxnative.cpp` and `rwparser/src/main/cpp/renderware/dffread.cpp`
- Platform declaration: `PLATFORM_XBOX = 5` in `renderware.h`

The Geometry extension dispatch checks a Native Data PLG containing a nested STRUCT with the same build value, reads its platform marker, and calls `readXboxNativeData` only when the marker equals Xbox platform value 5. The Skin plugin has a separate Xbox-specific path, `readXboxNativeSkin`; do not conflate skin metadata with collision surface geometry.

## Candidate Xbox geometry payload

The inspected `readXboxNativeData` behavior suggests this candidate layout after the nested STRUCT header and Xbox platform marker:

1. A 32-bit relative-size/position field is used to locate the vertex-data region; the reader then skips two bytes and reads a 16-bit split count.
2. The position immediately after the split count is retained as the split-block origin.
3. A 32-bit flag selects triangle-list versus triangle-strip interpretation.
4. A 32-bit vertex count and 32-bit vertex stride follow, then a 16-byte region is skipped by the reference implementation.
5. Each split has a fixed metadata region: 8 bytes skipped, a 32-bit index count, then 12 bytes skipped.
6. Split index arrays are read later, each aligned to a 16-byte boundary relative to the split-block origin. Indices are 16-bit values.
7. The vertex-data region is revisited and records are read using the Geometry STRUCT flags and the declared vertex stride.

Candidate per-vertex attributes observed in the reference implementation:

- Position: three little-endian float32 values.
- Packed normal: a 32-bit packed signed 11/11/10 representation when the declared stride differs from `0x28` and Geometry NORMALS is enabled.
- Color: four bytes reordered from BGRA to RGBA when PRELIT is enabled.
- UV: float32 pairs for TEXTURED/TEXTURED2 according to the geometry's UV-set count.
- Alternate normal: three float32 values read after UV data when the declared stride equals `0x28`.

The exact field offsets, meaning of the relative-size field, 16-byte skipped header, stride variants, packed-normal sign extension, and alignment rules must be confirmed against actual fixture bytes. The source's `cmpNormal` branch is not a sufficient formal record-layout specification.

## Separate Xbox skin payload

The reference `readXboxNativeSkin` path reads a nested STRUCT/platform marker, a bone count, two 256-entry signed 32-bit bone tables, and a four-word skin header. It then reads up to four byte weights per vertex, reads 16-bit bone references (divided by three and mapped through the first bone table), and finally reads 4x4 inverse matrices per bone.

This path has important unresolved details and unsafe assumptions in the reference implementation, including the relationship between the two bone tables, the meaning/range of the weight-count field, and bounds for the 256-entry lookup. It must be audited and fixture-tested independently. Bone weights, bone indices, and inverse matrices are skeletal metadata; they must never be converted into collision vertices or triangles.

## Legacy implementation risks

Do not port the reference stream code literally:

- It performs seeks and reads without a bounded payload abstraction or consistent short-read handling.
- The relative vertex offset, split count, split metadata, aligned index offsets, and vertex stride are not consistently checked against the enclosing chunk.
- It trusts split and vertex counts before allocating.
- It reads 16-bit indices but does not establish their validity against the decoded vertex count in this function.
- It relies on Geometry flags and a special stride comparison to select normal layouts without validating that the resulting record consumes exactly the declared stride.
- Packed normal bit extraction and sign extension require explicit, independently tested arithmetic.
- The skin reader uses fixed-size lookup tables and trusts counts from the payload; a malformed weight count can exceed the four-element arrays.
- Output vectors are mutated while decoding, so malformed input can leave partial results.

ColGenerator must use bounded spans, checked arithmetic, explicit little-endian reads, local decoder state, structured errors, configured resource limits, and transactional output.

## Required decoder boundary

The future module should be independent, for example:

- `native_xbox_decoder.hpp`
- `native_xbox_decoder.cpp`
- `test_native_xbox_decoder.cpp`

Inputs should include the bounded Native Data PLG/nested STRUCT payload, validated Geometry STRUCT metadata, validated BinMesh split metadata, and an explicit Xbox dispatch classification. Output should separate vertex attributes, split topology, and material-slot association. Skin metadata should be a separate optional result and must not be required to produce static collision geometry.

## Fixture gate required before implementation

Obtain at least one real, unmodified DFF containing Native Xbox geometry for the intended GTA SA target. Record:

1. Game/platform/build context, asset identity, acquisition source, and permission to use the fixture for testing.
2. File size and SHA-256.
3. Chunk offsets and lengths for Geometry STRUCT, BinMesh, Native Data PLG, nested STRUCT, vertex region, split metadata, and each index block.
4. Raw captures of the platform marker, offset/size fields, split count, flags, vertex count/stride, split metadata, alignment gaps, representative indices, and complete representative vertex records.
5. Independently checked expected positions, normals, UV/color values where present, and final triangle topology, including list/strip interpretation.
6. The independent inspection tool and version.
7. A second fixture if possible, covering a different stride/flag combination or multiple splits.

Do not commit copyrighted game assets. Use a legally distributable minimal sample or a controlled local fixture path with provenance and hash metadata. Synthetic fixtures can test bounds and error handling, but cannot establish Xbox asset compatibility.

## Required tests

Positive tests must cover each fixture-observed vertex stride, normal representation, enabled attribute combination, split count, alignment case, index type, and primitive topology. Negative tests must cover wrong platform marker, malformed nested chunk, truncated fixed header, invalid relative vertex offset, split-count overflow, truncated split metadata, misaligned/out-of-range index arrays, invalid indices, invalid vertex stride, attribute record/stride mismatch, packed-normal edge values, non-finite floats, excessive counts, and trailing/truncated vertex data.

If Xbox skin decoding is implemented, test truncated bone tables/header, invalid weight count, invalid bone references, invalid inverse-matrix ranges, and every supported weight encoding independently.

Run host CTest plus ASan/UBSan. Android ARM64 runtime validation is a separate gate.

## Status

**Xbox source path audited; candidate split/index/vertex-record behavior documented; Native Xbox geometry and skin decoding remain unsupported and unverified.** Do not claim Xbox support until fixture-derived tests, host validation, and target runtime validation pass.

## References

- Xbox decoder: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/xboxnative.cpp
- Native Data PLG and Skin dispatch: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/dffread.cpp
- Platform declarations: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/renderware.h
