# Verified scanner prototype (ncs2)

`verified.h` is an independent read-only COL2/COL3 semantic decoder with bounded record access, sphere/box surface data, compressed mesh, face groups and COL3 shadow mesh. `COLL` and `COL4` are recognized but not decoded. Lines/cones and triangle planes remain opaque. Counts for vertex arrays are inferred from referenced indices, not guaranteed complete. This does not replace the earlier scanner API or connect to Android JNI.

Local host test executed with `c++ -std=c++17 -Wall -Wextra -pedantic scanner/verified_test.cpp -o verified_test && ./verified_test`. Three synthetic regression cases passed: valid COL3 mesh, invalid high face index, and invalid record length. No original GTA assets or Android runtime were tested. No ENGINE_VERIFIED claim.
