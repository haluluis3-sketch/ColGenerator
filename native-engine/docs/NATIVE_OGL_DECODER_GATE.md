# Native OGL geometry decoder: evidence and implementation gate

## Decision

Do not implement or enable Native OGL vertex decoding yet. Keep the current `UnsupportedNativeGeometry` result as the fail-closed behavior. The native OGL path must be a decoder module separate from the non-native Geometry STRUCT/BinMesh decoder and from the PS2/Xbox paths.

The source audit establishes a candidate payload layout, but the repository currently contains no provenance-recorded real OGL DFF fixture. Source-code inspection and synthetic byte arrays are not sufficient to verify the layout used by the intended GTA San Andreas assets.

## Source evidence reviewed

The audited Lime-blur/rwparser snapshot contains:

- `rwparser/src/main/cpp/renderware/dffread.cpp`, `Geometry::readExtension`: dispatches the Geometry extension's Native Data PLG (chunk `0x510`). It distinguishes a nested STRUCT/platform-tagged payload from the fallback OGL reader.
- `rwparser/src/main/cpp/renderware/oglnative.cpp`, `Geometry::readOglNativeData`: reads an attribute count, a descriptor table, then attribute data.
- `rwparser/src/main/cpp/renderware/renderware.h`: identifies OGL as platform value `2`, PS2 as `4`, and Xbox as `5`.

Audited upstream snapshot: `Lime-blur/rwparser`, commit `616e98cebd069de0633fc3737ee56a2add5258c8`.

A second implementation family exists in DragonFF's `native_wdgl.py`; it must not be silently treated as byte-for-byte equivalent to the rwparser OGL path. Keep War Drum/WDGL-specific handling out of the initial OGL decoder until its dispatch signature and fixtures are independently established.

## Candidate rwparser OGL payload layout

The inspected `readOglNativeData` implementation indicates this candidate layout inside the Native Data PLG payload. Important dispatch caveat: in this rwparser revision, the Native Data PLG branch first checks whether the payload begins with a nested STRUCT chunk carrying the expected build signature; recognized PS2/Xbox platform values use their own paths, while the fallback calls the OGL reader. Although the header declares OGL platform value `2`, this fallback does not itself prove an explicit OGL platform marker. The fixture must therefore prove the dispatch signature rather than treating every non-PS2/Xbox payload as OGL.

1. A little-endian `uint32` attribute count (`nattribs`).
2. `nattribs` descriptors, each containing six 32-bit fields in this order:
   - attribute semantic ID;
   - scalar storage type;
   - normalized flag;
   - component count;
   - per-vertex stride in bytes;
   - byte offset from the beginning of the attribute-data region.
3. Attribute data addressed independently through each descriptor's offset and stride, iterated for the Geometry STRUCT's `vertexCount`.

The inspected rwparser semantic IDs are: vertices `0`, UVs `1`, normals `2`, colors `3`, weights `4`, and indices `5`. Its scalar type IDs are: float `0`, signed byte `1`, unsigned byte `2`, signed 16-bit `3`, and unsigned 16-bit `4`.

This is a source-derived candidate contract, not a verified GTA SA asset contract. In particular, do not assume all OGL assets use the same descriptor set, component counts, normalization convention, UV scale, skin layout, or BinMesh index representation.

## Safety and correctness requirements for the future decoder

The decoder must receive a bounded Native Data PLG payload span and the already validated Geometry metadata. It must not read from the whole DFF buffer using unchecked absolute offsets.

Before reading any attribute:

- Validate the attribute count against a configured cap and prove the complete descriptor table fits in the payload.
- Validate semantic and scalar type IDs; reject unknown values rather than skipping them silently.
- Validate component counts per semantic and enforce a documented maximum.
- Derive scalar width from the storage type using checked arithmetic.
- Validate stride is large enough for the attribute element and calculate the final accessed byte with overflow-safe arithmetic:
  `offset + (vertexCount - 1) * stride + componentCount * scalarWidth`.
- Require the calculated byte range to remain inside the attribute-data region.
- Validate normalized integer conversion explicitly, including signed minimum values, and reject non-finite decoded floats.
- Define duplicate-semantic behavior, overlapping ranges, zero-vertex behavior, and optional-attribute behavior explicitly.
- Preserve raw descriptor metadata for diagnostics and reproducibility.
- Do not reinterpret skin weights/indices as collision geometry. Position attributes and topology must be resolved independently.
- Keep Native OGL topology selection explicit: validate whether BinMesh indices are present and authoritative for the fixture family before building triangles. Never infer topology from a guessed payload size.

The initial implementation should expose a dedicated API and result/error type (for example, `decode_native_ogl_geometry`) in its own header/source pair. The non-native decoder must remain unchanged except for an explicit dispatch point after the Native Data PLG payload has been classified.

## Fixture gate required before implementation

No OGL decoder implementation should be merged until all of the following are available:

1. At least one real, unmodified DFF fixture from the intended GTA SA target/platform that contains the exact Native Data PLG path being implemented.
2. Fixture provenance: game/platform/build context, acquisition/source description, file size, and SHA-256. Do not commit copyrighted game assets; keep fixture access controlled and record a reproducible local fixture path or a legally distributable minimal sample.
3. A chunk-level capture showing the Geometry STRUCT vertex count, Native Data PLG boundaries, dispatch signature, descriptor count/table, and attribute-data byte range.
4. Independently checked expected values for a sample of decoded positions and any topology indices, with the checking tool/version recorded. A second independently sourced fixture is strongly preferred to detect exporter-specific assumptions.
5. Positive tests for every supported semantic/type combination actually present in the fixture, plus negative tests for truncated descriptor tables, invalid types/semantics, impossible component counts, undersized strides, offsets outside the data region, arithmetic overflow, and non-finite float values.
6. A host CTest run and sanitizer run. The decoder must return structured errors without out-of-bounds reads, process termination, or partial success masquerading as valid geometry.

Until the fixture gate is satisfied, the only valid status is: OGL layout candidate audited; Native OGL vertex decoding unsupported and unverified.

## References

- Lime-blur/rwparser source snapshot: https://github.com/Lime-blur/rwparser/tree/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware
- OGL decoder source: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/oglnative.cpp
- OGL dispatch source: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/dffread.cpp
- Platform and chunk declarations: https://github.com/Lime-blur/rwparser/blob/616e98cebd069de0633fc3737ee56a2add5258c8/rwparser/src/main/cpp/renderware/renderware.h
- Independent format reference for RenderWare native data and platform IDs: https://github.com/aap/rwtools/blob/master/include/renderware.h
