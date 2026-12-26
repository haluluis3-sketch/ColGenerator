# Unified Verification Contract — v1

## Purpose

All ColGenerator verification lanes publish one versioned JSON contract:
`colgen.verification.v1`. The C++ host regression, independent parser comparison,
COL3 readback, and Android instrumentation are stages in the same report. They
must identify the same input fixture by SHA-256 and byte size.

Schema: `colgen.verification.v1.schema.json`.

## Required invariants

1. A fixture identity is the SHA-256 and byte size of the exact bytes consumed.
   Filename and fixture ID are labels, never identity.
2. The engine commit, compiler/build identity, and Android ABI/device identity
   are recorded where applicable.
3. Each stage has its own status: `PASS`, `FAIL`, `BLOCKED`, or `NOT_RUN`.
4. Every unexplained mismatch is a structured difference with a stable
   `DIFF_*` code, severity, data path, values, and tolerance where applicable.
5. A release gate is `PASS` only when every required stage passed and there are
   no unresolved `ERROR` or `CRITICAL` differences. Missing evidence is
   `BLOCKED`, not `PASS`.
6. Source DFF triangle counts must not be compared directly with optimized COL
   face counts unless the selected pipeline explicitly promises topology
   preservation. Compare source parsing and COL serialization at their own
   boundaries.

## Stage boundaries

- `dff_intake`: C++ chunk/document parsing and projection into immutable
  `SourceGeometry`.
- `collision_generation`: C++ transform resolution, geometry processing, and
  COL3 serialization.
- `col3_readback`: C++ decoding of the exact emitted COL3 bytes.
- `independent_dff`: rwfury (and optional DragonFF) parsing of the same DFF.
- `independent_col3`: rwfury/SA SDK parsing of the emitted COL3.
- `android_runtime`: the same C++ core invoked through JNI on the declared ABI.

Numerical comparisons must declare the tolerance and its derivation. COL3
quantization tolerances must derive from the codec's actual quantization and
bounds, not a generic epsilon. Structural comparisons (chunk types, counts,
indices, flags, split ranges, material slots) are exact unless a format rule
explicitly permits variation.

## Real fixture: barrio3b_lae

The manifest pins the user-supplied DFF:
- SHA-256: `2f85548bf5cc02153fb1cb472963a1f8a67bb6cf22c49f1972a53d4136cd5396`
- Size: 83,478 bytes
- 1 Geometry, 1 Atomic, 1,682 vertices, 1,678 STRUCT/BinMesh triangles,
  10 BinMesh splits and 5,034 BinMesh indices.
- Geometry chunk header offset: 358.
- Geometry Extension plugin inventory and payload digests are recorded in
  `tests/fixtures/barrio3b_lae.manifest.json`.

The original binary is intentionally not committed because its upstream
redistribution provenance was not supplied. The C++ regression runner is
`colgen_real_dff_regression_tests`; set
`COLGEN_REAL_DFF_FIXTURE` to the exact licensed binary. It checks the pinned
file identity, canonical intake, source bounds, plugin inventory, C++ COL3
generation, and C++ COL3 readback. It writes the v1 JSON report to stdout and,
when set, to `COLGEN_VERIFICATION_REPORT`.

When the binary is absent, the executable exits with CTest skip code 77 and
emits a `BLOCKED` report. This is deliberately not a passing real-fixture test.
CI can still verify compilation and synthetic regression, but the real-fixture
release gate remains blocked until the exact binary is supplied to the runner.

## CI source integrity

The DFF workflow checks out `${{ github.sha }}`, then verifies that
`git rev-parse HEAD` equals that value. It must never download a mutable
branch snapshot as the source under test. For pull requests, this tests the
event's merge revision; the report retains the event SHA so the tested revision
is traceable.

## Release policy

- Any valid fixture failure: `FAIL`.
- Any unexplained critical differential mismatch: `FAIL`.
- Native crash or memory-safety finding: `FAIL`.
- Missing real fixture, missing reference runtime, or missing Android device
  evidence: `BLOCKED`.
- Only all required stage results `PASS` with no unresolved critical
  differences can produce release gate `PASS`.
