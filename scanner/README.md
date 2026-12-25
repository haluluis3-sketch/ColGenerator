# Native Collision Scanner: prototype

Read-only C++17 scanner. Build with `cmake -S scanner -B build && cmake --build build && ctest --test-dir build --output-on-failure`.

Scope: bounded multi-record indexing; COL2/COL3 header parsing; sphere/box array bounds checks; face index and compressed coordinate reading; face groups; COL3 shadow mesh. Raw vertex integers are preserved; divide by 128 for coordinate display.

**Limitations:** COLL/COL4 are indexed only. Sphere/box payloads are bounds-checked but not yet decoded into semantic objects. Lines/cones and triangle planes are opaque. Face group bounds, section overlaps, source bytes preservation, DFF/IMG adapters, JNI, fuzzing, independent parser comparison, original game asset tests, and Android engine tests are not implemented. Vertex counts are inferred from referenced indices, not proven full section counts. This is NOT engine verified.

References: https://<scrubbed-url-domain>/wiki/Collision_File and https://<scrubbed-url-domain>/Parik27/DragonFF/blob/master/gtaLib/col.py
