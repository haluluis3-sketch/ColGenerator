#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace colgen {

struct Vec3d {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Vec3f {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct TriangleIndices {
    std::uint32_t i0 = 0;
    std::uint32_t i1 = 0;
    std::uint32_t i2 = 0;
};

// Row-major 4x4 affine/homogeneous transform matrix in double precision.
// Transform-preserving contract: applied once per vertex as M_hierarchy * P_local.
struct Mat4d {
    std::array<double, 16> m{
        1.0, 0.0, 0.0, 0.0,
        0.0, 1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0
    };
};

struct Aabb3d {
    Vec3d min{};
    Vec3d max{};
    bool valid = false;
};

struct BoundingSphere3d {
    Vec3d center{};
    double radius = 0.0;
    bool valid = false;
};

enum class GeometryKind : std::uint8_t {
    StandardGeometry = 0,
    NativeGeometry,
    SkinnedGeometry,
    IncompleteGeometry,
    UnsupportedGeometry
};

// Semantic role of the model. This is metadata, not a physical collision surface.
enum class ObjectCategory : std::uint8_t {
    Unknown = 0, Ground, Road, Wall, Fence, Tree, Building, Prop, Vehicle, Water
};

enum class ColTargetFormat : std::uint8_t {
    Col2 = 2,
    Col3 = 3,
    Col4Experimental = 4
};

}  // namespace colgen