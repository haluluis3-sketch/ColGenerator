# COL2/COL3 binary layout and precision validation

## Scope

This document defines the supported static collision subset emitted by ColGenerator. The layout is cross-checked against the GTA San Andreas loader implementation in `gta-reversed` and the RenderWare collision format documentation. It is not a claim that every optional COL field is implemented.

## Primary implementation references

- GTA SA runtime-side loader: [`CFileLoader::LoadCollisionModelVer2/Ver3`](https://github.com/gta-reversed/gta-reversed/blob/master/source/game_sa/FileLoader.cpp).
- GTA SA header structures and field widths: [`ColHelpers.h`](https://github.com/gta-reversed/gta-reversed/blob/7beed6d04dc4a113dcce06e096c1d432882896de/source/game_sa/Collision/ColHelpers.h).
- Community format description: [Grand Theft Wiki — Collision File](https://www.grandtheftwiki.com/Collision_File).
- Modding interoperability note: [MTA Wiki — Element/COL](https://wiki.multitheftauto.com/wiki/Element/COL).

The engine source is the stronger reference for field widths, field order, and runtime pointer resolution. Community format pages provide useful cross-checks for fixed-point vertices, padding, and optional face groups.

## File header

The file-level header is 32 bytes:

| File offset | Type | Field |
|---:|---|---|
| 0 | char[4] | FourCC: `COL2` or `COL3` |
| 4 | uint32 | Data size excluding the first 8 bytes |
| 8 | char[20] | Model name |
| 28 | uint16 | Model ID |
| 30 | uint16 | Reserved |

The 40-byte bounds block starts at file offset 32 and contains the AABB minimum, AABB maximum, bounding-sphere center, and bounding-sphere radius as float32 values.

All section offsets in the versioned header are relative to the byte immediately after the FourCC. This is why the file-absolute position corresponding to an offset field is `offset + 4`.

## COL2 versioned header

The COL2 header begins at file offset 72. Its size is 76 bytes, so the first payload byte follows at file offset 108.

| File offset | Type | Field |
|---:|---|---|
| 72 | uint16 | Sphere count |
| 74 | uint16 | Box count |
| 76 | uint16 | Face count |
| 78 | uint8 | Line count |
| 79 | uint8 | Alignment byte |
| 80 | uint32 | Flags |
| 84 | uint32 | Sphere section offset |
| 88 | uint32 | Box section offset |
| 92 | uint32 | Line section offset |
| 96 | uint32 | Vertex section offset |
| 100 | uint32 | Face section offset |
| 104 | uint32 | Triangle-plane section offset |

## COL3 extension

COL3 inherits the COL2 header and appends 12 bytes:

| File offset | Type | Field |
|---:|---|---|
| 108 | uint32 | Shadow face count |
| 112 | uint32 | Shadow vertex section offset |
| 116 | uint32 | Shadow face section offset |

The complete COL3 versioned header is 88 bytes, ending at file offset 120.

## Flags

The engine-side `ColHelpers.h` documents these bits:

- `0x01`: disk/cone mode flag. The loader's V2/V3 path sets the runtime disk-mode field to false; ColGenerator preserves the bit as recognized but does not emit it.
- `0x02`: non-empty collision model.
- `0x08`: face groups.
- `0x10`: COL3 shadow mesh.

ColGenerator currently emits `0x02` when the main collision model has at least one sphere, box, or face. It adds `0x10` when shadow faces are present. Face groups are explicitly unsupported in the reader/writer at this stage; a file with that flag is rejected instead of silently decoded with an incorrect layout.

## Supported records

- Sphere record: 20 bytes (center, radius, 4-byte surface).
- Box record: 28 bytes (min, max, 4-byte surface).
- Compressed vertex: three signed int16 components, decoded as `value / 128.0`.
- Face record: three uint16 vertex indices plus material and light bytes (8 bytes).
- Vertex count is not an explicit header field. For the currently supported ungrouped mesh subset, it is inferred from the vertex-to-face section extent after accounting for 2-byte padding used for 4-byte alignment.
- The face count is uint16 in the V2 header. The writer rejects counts that cannot be represented by that field.

## Validation contract

The writer and reader must not be treated as independent evidence if they only validate each other's assumptions. Tests therefore assert the literal serialized byte offsets and integer widths in addition to round-trip tests.

Before serialization, ColGenerator validates:

1. Finite coordinates, valid bounds, valid indices, primitive limits, and section count limits.
2. The fixed-point coordinate range and maximum vertex displacement after quantization.
3. Triangle topology after fixed-point quantization. A source face that becomes zero-area or flips orientation is rejected. Shadow faces receive the same check.
4. Section offset alignment, section extents, no overlap, flags/count consistency, line/plane support boundaries, and face index range during readback.

The fixed-point step is 1/128 model unit. A model can pass a per-vertex position-error threshold and still fail triangle preservation: very small triangles can collapse after rounding. The face topology check is therefore a separate L4 numerical-accuracy gate.

## Explicitly unsupported

- Face-group encoding/decoding (`flags & 0x08`).
- Line records (`nLines` or a non-zero line offset).
- Triangle-plane records (non-zero `offPlanes`).
- COL3 shadow data is validated for section extents and triangle topology, but shadow-generation strategy and in-game visual equivalence are not claimed.
- COL4 remains experimental and is not asserted to be GTA SA runtime-compatible.

A rejected unsupported feature is preferable to silently accepting a file whose offsets or index interpretation are wrong.
