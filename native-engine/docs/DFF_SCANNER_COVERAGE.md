# DFF scanner coverage and validation policy

## Purpose
This document describes what the current DFF scanner actually validates. It is a coverage statement, not a claim of universal RenderWare or GTA compatibility.

## Format references used
- [RenderWare binary stream file — The GTA Wiki](https://thegta.wiki/wiki/renderware-binary-stream-file/): 12-byte section headers, section IDs, hierarchy and Rockstar-specific plugin IDs.
- [DragonFF](https://github.com/Parik27/DragonFF): active GTA RenderWare import/export implementation. Its documented features include DFF import/export, skin, multiple UV maps, material effects, Rockstar extensions, 2D effects and COL handling.
- [DragonFF DFF reader](https://github.com/Parik27/DragonFF/blob/master/gtaLib/dff.py): implementation reference for section IDs, Native Data PLG (0x510), Bin Mesh PLG (0x50E), Skin PLG (0x116), HAnim PLG (0x11E), native platform IDs and geometry flags.
- [SAEncyclopedia — Clumps and Texture Dictionaries](https://github.com/TsyVM/SAEncyclopedia/blob/main/C7-RenderWare-Stream/03-clumps-and-txd.md): documents CLUMP child order as STRUCT, FrameList, GeometryList, ATOMIC objects, then clump Extension. Its structure findings are based on sampled DFF files; payload details are treated separately.

These are implementation/modding references, not substitutes for fixtures from the exact game, platform and exporter. Differences must be resolved against fixtures rather than guessed.

## Scanner guarantees
The chunk scanner:
- Reads little-endian 12-byte RenderWare section headers.
- Bounds every child payload by its enclosing section before advancing.
- Applies file-size, chunk-count and nesting-depth limits.
- Retains source offsets, declared payload lengths and library IDs.
- Recursively exposes known container chunks, including CLUMP, FrameList, Geometry, Material, MaterialList, Atomic, Light, Camera, Extension, Texture, TextureNative and TextureDictionary.
- Keeps unknown section/plugin IDs as opaque leaf nodes. Unknown payload bytes are not reinterpreted as child headers.

The DFF document decoder:
- Validates the CLUMP primary STRUCT and its version-dependent object counts.
- Validates FrameList and GeometryList placement, Atomics, and counted Light/Camera attachments.
- Validates frame record boundaries, parent indices and hierarchy cycles.
- Validates Geometry counts, arrays, morph-target records, triangle indices and optional BinMesh split/index topology.
- Resolves MaterialList slots and validates triangle/split material references.
- Correlates the Geometry native marker with exactly one Native Data PLG; native platform payload remains opaque and unsupported.
- Requires decoded Geometry STRUCT payloads to be consumed exactly. Undecoded trailing bytes are rejected, not silently ignored.

## Explicitly unsupported
The scanner does not claim to decode these into collision-ready vertex/topology arrays:
- Native OGL, PS2, Xbox, D3D and other Native Data PLG payloads.
- Skin PLG bind-pose/bone weighting and HAnim hierarchy decoding.
- Vendor-specific geometry plugins beyond the explicitly decoded BinMesh and material metadata.
- Every legacy RenderWare exporter/version/platform variant. A variant is supported only after a provenance-recorded fixture and expected-value regression test is added.

Unknown plugin payloads remain opaque where the enclosing section is a known container. A successful chunk scan is not a successful geometry decode.

## Fixture requirements before expanding support
For each newly supported exporter/platform/version, add a provenance-recorded fixture or minimized byte-exact reproducer with expected values for:
- chunk tree and section boundaries;
- library/version identifiers;
- CLUMP/FrameList/GeometryList/Atomic relationships;
- vertex and morph-target arrays;
- STRUCT triangles and BinMesh splits/indices;
- MaterialList references;
- extension/plugin IDs and payload lengths;
- malformed, truncated and over-limit negative cases.

The barrio3b_lae regression remains a reduced fixture: it captures the three-frame/two-Light arrangement and exact raw transform bits without checking the full source model into the repository.

## Validation levels
- Chunk integrity: section boundaries and parser resource limits are valid.
- Document integrity: DFF references and structural counts resolve.
- Geometry decode: standard Geometry STRUCT/BinMesh arrays are decoded and validated.
- Collision pipeline: supported static geometry is converted to COL3 and passes internal checks.

None of these levels alone proves in-game collision behavior. GTA San Andreas runtime verification is a separate gate.