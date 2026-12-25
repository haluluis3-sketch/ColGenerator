# Scanner validation evidence

Host checks performed locally: 3 synthetic regression cases passed; 12,000 deterministic mutation cases passed under normal C++17 and UBSan; one synthetic COL3 file matched an independent Python `struct` reference checker for record counts. ASan+LSan could not complete in the sandbox because LeakSanitizer reported a ptrace environment failure, not a diagnosed parser bug. The tests do NOT establish production correctness.

Build: `cmake -S scanner -B build && cmake --build build && ctest --test-dir build --output-on-failure`.

Differential count check on user-provided, legally obtained COL2/COL3 files: `python3 scanner/reference_check.py --inspector build/ncs_inspect path/to/file.col`. This Python implementation is independent code but only cross-checks record boundaries, counts and basic section extents. It does not validate every byte or game semantics. It is not a third-party parser comparison.

Original Rockstar COL corpus: NOT AVAILABLE / NOT TESTED. No source hashes, corpus pass rate, or engine verification can be claimed. COL4/COLL semantic decoding, lines/cones, triangle planes, full byte roundtrip, JNI, and Android runtime tests remain open.
