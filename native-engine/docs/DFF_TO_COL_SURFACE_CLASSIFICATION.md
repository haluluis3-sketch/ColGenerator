# DFF material provenance and GTA collision surface classification

## Problem

A RenderWare DFF material and a GTA collision surface are different concepts.

DFF MaterialList entries describe render materials. Their local definition order, MaterialList slot, and source-wide canonical identity are file-structure references. They are not GTA SA `eSurfaceType` values and must not be copied into the collision face material byte.

GTA SA collision surfaces are a separate physical-material enumeration loaded from `surfinfo.dat`. Their IDs influence surface behavior such as walking/vehicle effects, not the DFF material's rendering identity.

## Current authoritative/reproducible references

- GTA SA collision loader and header fields: [gta-reversed FileLoader.cpp](https://github.com/gta-reversed/gta-reversed/blob/master/source/game_sa/FileLoader.cpp).
- GTA SA surface IDs (extracted from `surfinfo.dat`): [Multi Theft Auto Surface Materials](https://wiki.preview.multitheftauto.com/reference/ID_Lists/Surface_Materials).
- A second published list: [Multi Theft Auto Material IDs](https://wiki.multitheftauto.com/wiki/Material_IDs).
- RenderWare DFF parser implementation: [DragonFF dff.py](https://github.com/Parik27/DragonFF/blob/master/gtaLib/dff.py).

MTA's list labels surface ID `0` as `Default`, `1` as `Tarmac`, `4` as `Pavement`, and other IDs as physical surfaces. This confirms that a collision surface ID is a semantic game value, not the ordinal of a DFF material definition.

## Current ColGenerator behavior

- Immutable SourceGeometry retains the original source material identity, MaterialList slot, and Geometry-local material-definition ordinal.
- DFF collision preparation validates those references against their original source ranges.
- It does not infer GTA physical material from DFF material order, diffuse RGBA, or render flags.
- Until the material classifier is implemented, all generated mesh faces receive explicit GTA surface ID `0` (`Default`).
- This fallback is deterministic and safer than silently mapping unrelated identifiers. It does not claim that every surface in the source model is physically "Default".

## Requirements for a future classifier

1. Decode and retain texture names, masks, material extension data, and user data where present.
2. Define explicit, versioned mapping rules from available source evidence to GTA `eSurfaceType`.
3. Support user override by model, Geometry, MaterialList slot, and/or connected collision component.
4. Record the rule ID, matched evidence, output surface ID, and confidence in the geometry lifecycle trace.
5. Use the deterministic Default fallback when evidence is missing or ambiguous; never infer physical material from color alone.
6. Validate all output values against the target game's known surface table and preserve unknown source material data as provenance.

## Release gate

The output must not be labelled semantically surface-classified until the classifier has independent fixture tests. Geometry parsing and COL byte integrity do not prove that collision material behavior is correct in-game.
