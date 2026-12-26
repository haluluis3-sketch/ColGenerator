# DFF fixture corpus

This directory is reserved for provenance-recorded RenderWare DFF test fixtures and their expected extraction metadata.

## Current state

No real GTA San Andreas DFF fixture is currently committed or registered in this corpus. Existing DFF unit tests construct synthetic byte sequences in C++ and validate parser contracts only. They do not establish compatibility with game assets.

Do not add copyrighted game assets to the repository. Use one of these approaches:

1. A legally distributable minimal DFF fixture committed with its license and provenance.
2. A locally supplied fixture kept outside Git, with a manifest committed here containing its SHA-256 and expected extraction data.
3. A fixture distributed by its author under terms that explicitly permit this test use.

## Required manifest fields

Each real fixture must record:

- stable fixture ID and descriptive asset name;
- game title, platform, game/build version, and asset context;
- acquisition/source URL or source description and permission/license;
- original filename, byte size, and SHA-256;
- RenderWare version/library IDs and relevant chunk offsets/lengths;
- Geometry STRUCT, BinMesh, MaterialList, FrameList, GeometryList, and Atomic relationships present in the file;
- expected vertex count, morph-target count, triangle count, split count, material-slot mapping, and supported/unsupported feature status;
- independently extracted reference positions and triangle topology, with coordinate convention and numeric tolerance;
- independent inspection tool name/version and extraction procedure;
- whether the fixture is checked into Git or supplied through a local CI secret/artifact path.

## Fixture acceptance

A fixture is not accepted merely because ColGenerator parses it. Its decoded structure and geometry must be compared against an independent parser or manually verified byte-level extraction. Record exact expected values or a deterministic reference digest together with the method used to produce it.

Every supported feature needs at least one positive fixture. Malformed-input tests remain synthetic and must separately cover truncation, invalid offsets, impossible counts, invalid indices, invalid references, non-finite floats, and resource limits.

Never label a game/platform format as supported from synthetic tests alone.
