#include "colgen/basic_collision_generator.hpp"
#include "colgen/structural_analysis.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace colgen::col_geom {
namespace {

constexpr double kGeometryEpsilon = 1e-12;
constexpr std::size_t kMaxColRecords = 1000000;

struct ComponentBucket {
    std::uint32_t id = 0;
    Aabb3d bounds{};
    std::vector<std::uint32_t> triangles;
};

struct EdgeKey {
    std::uint32_t a = 0;
    std::uint32_t b = 0;
    bool operator<(const EdgeKey& rhs) const noexcept {
        return std::tie(a, b) < std::tie(rhs.a, rhs.b);
    }
};

struct EdgeUse {
    std::uint32_t count = 0;
    int direction_balance = 0;
};

// The upstream triangle_component_ids identify a Geometry/Atomic ownership
// domain; they are not connected-component labels. Build collision components
// from shared undirected edges so disconnected islands inside one Atomic are
// classified independently and can never inflate one another's volume/fill.
std::vector<std::uint32_t> edge_connected_components(const CanonicalGeometry& geometry) {
    const std::size_t count = geometry.triangles.size();
    std::vector<std::uint32_t> parent(count);
    for (std::size_t i = 0; i < count; ++i) parent[i] = static_cast<std::uint32_t>(i);

    const auto root = [&parent](std::uint32_t value) {
        std::uint32_t current = value;
        while (parent[current] != current) {
            parent[current] = parent[parent[current]];
            current = parent[current];
        }
        return current;
    };
    const auto unite = [&parent, &root](std::uint32_t left, std::uint32_t right) {
        left = root(left);
        right = root(right);
        if (left != right) parent[right] = left;
    };

    // Scope edge identity to the source Geometry/Atomic owner. Even if two
    // independently instanced meshes happen to share numeric indices, they
    // must not be merged into one collision primitive.
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>, std::uint32_t> first_use;
    for (std::size_t triangle_index = 0; triangle_index < count; ++triangle_index) {
        const auto& triangle = geometry.triangles[triangle_index];
        const std::uint32_t owner = triangle_index < geometry.triangle_component_ids.size()
            ? geometry.triangle_component_ids[triangle_index] : 0U;
        const std::uint32_t from[3] = {triangle.i0, triangle.i1, triangle.i2};
        const std::uint32_t to[3] = {triangle.i1, triangle.i2, triangle.i0};
        for (std::size_t edge = 0; edge < 3U; ++edge) {
            const auto key = std::make_tuple(owner, std::min(from[edge], to[edge]),
                                             std::max(from[edge], to[edge]));
            const auto inserted = first_use.emplace(key, static_cast<std::uint32_t>(triangle_index));
            if (!inserted.second) unite(static_cast<std::uint32_t>(triangle_index), inserted.first->second);
        }
    }

    // Stable IDs are assigned in first-triangle encounter order, matching
    // the StructuralAnalysisEngine's surface-component contract.
    std::map<std::uint32_t, std::uint32_t> stable_ids;
    std::vector<std::uint32_t> components(count);
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t component_root = root(static_cast<std::uint32_t>(i));
        const auto inserted = stable_ids.emplace(
            component_root, static_cast<std::uint32_t>(stable_ids.size()));
        components[i] = inserted.first->second;
    }
    return components;
}

void add_error(DiagnosticLog& log, const char* id, const std::string& cause,
               ErrorSeverity severity, const char* recommendation) {
    log.errors.push_back({id, "05. Collision Geometry Engine", cause,
                          severity, recommendation});
}

bool finite(const Vec3d& p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

Vec3d subtract(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3d cross(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.y*b.z - a.z*b.y, a.z*b.x - a.x*b.z, a.x*b.y - a.y*b.x};
}

double dot(const Vec3d& a, const Vec3d& b) noexcept {
    return a.x*b.x + a.y*b.y + a.z*b.z;
}

double length(const Vec3d& v) noexcept {
    return std::sqrt(dot(v, v));
}

void expand(Aabb3d& b, const Vec3d& p) {
    if (!b.valid) {
        b.min = p;
        b.max = p;
        b.valid = true;
        return;
    }
    b.min = {std::min(b.min.x,p.x), std::min(b.min.y,p.y), std::min(b.min.z,p.z)};
    b.max = {std::max(b.max.x,p.x), std::max(b.max.y,p.y), std::max(b.max.z,p.z)};
}

void merge(Aabb3d& dst, const Aabb3d& src) {
    if (src.valid) {
        expand(dst, src.min);
        expand(dst, src.max);
    }
}

bool closed_consistently_oriented(const CanonicalGeometry& g,
                                  const ComponentBucket& component) {
    std::map<EdgeKey, EdgeUse> edges;
    for (const auto ti : component.triangles) {
        const auto& t = g.triangles[ti];
        const std::uint32_t from[3] = {t.i0, t.i1, t.i2};
        const std::uint32_t to[3] = {t.i1, t.i2, t.i0};
        for (int i = 0; i < 3; ++i) {
            const auto lo = std::min(from[i], to[i]);
            const auto hi = std::max(from[i], to[i]);
            auto& use = edges[{lo, hi}];
            ++use.count;
            use.direction_balance += from[i] < to[i] ? 1 : -1;
        }
    }
    return !edges.empty() && std::all_of(edges.begin(), edges.end(),
        [](const auto& entry) {
            return entry.second.count == 2 && entry.second.direction_balance == 0;
        });
}

struct ShapeMetrics {
    double dx = 0.0;
    double dy = 0.0;
    double dz = 0.0;
    double volume = 0.0;
    double area = 0.0;
    double fill_ratio = 0.0;
    double aspect_ratio = std::numeric_limits<double>::infinity();
    double sphericity = 0.0;
    bool closed = false;
    bool convex = false;
};

ShapeMetrics measure_component(const CanonicalGeometry& g,
                               const ComponentBucket& component) {
    ShapeMetrics m{};
    if (!component.bounds.valid) return m;
    m.dx = component.bounds.max.x - component.bounds.min.x;
    m.dy = component.bounds.max.y - component.bounds.min.y;
    m.dz = component.bounds.max.z - component.bounds.min.z;
    const double min_dim = std::min({m.dx, m.dy, m.dz});
    const double max_dim = std::max({m.dx, m.dy, m.dz});
    if (min_dim > kGeometryEpsilon) m.aspect_ratio = max_dim / min_dim;

    // Tetrahedral volume is translation-invariant for a closed shell. Use
    // a component-local reference point instead of world origin to reduce
    // cancellation when a model is positioned far from (0,0,0).
    const Vec3d volume_reference{
        (component.bounds.min.x + component.bounds.max.x) * 0.5,
        (component.bounds.min.y + component.bounds.max.y) * 0.5,
        (component.bounds.min.z + component.bounds.max.z) * 0.5
    };
    double signed_volume_x6 = 0.0;
    for (const auto ti : component.triangles) {
        const auto& t = g.triangles[ti];
        const auto& a = g.vertices[t.i0];
        const auto& b = g.vertices[t.i1];
        const auto& c = g.vertices[t.i2];
        signed_volume_x6 += dot(
            subtract(a, volume_reference),
            cross(subtract(b, volume_reference), subtract(c, volume_reference)));
        m.area += 0.5 * length(cross(subtract(b, a), subtract(c, a)));
    }
    m.closed = closed_consistently_oriented(g, component);
    if (m.closed) m.volume = std::fabs(signed_volume_x6) / 6.0;

    // A watertight, high-fill mesh can still be concave. Replacing such a
    // component with its AABB would seal notches/cavities and change the
    // walkable/blocked volume. Prove convexity by checking every source vertex
    // against every oriented face half-space. If the test would be too costly,
    // conservatively leave the component on the exact triangle-mesh path.
    constexpr std::size_t kMaxConvexityTriangles = 1'000'000U;
    if (m.closed && !component.triangles.empty() &&
        component.triangles.size() <= kMaxConvexityTriangles) {
        std::vector<std::uint32_t> component_vertices;
        component_vertices.reserve(component.triangles.size() * 3U);
        for (const auto triangle_index : component.triangles) {
            const auto& triangle = g.triangles[triangle_index];
            component_vertices.push_back(triangle.i0);
            component_vertices.push_back(triangle.i1);
            component_vertices.push_back(triangle.i2);
        }
        std::sort(component_vertices.begin(), component_vertices.end());
        component_vertices.erase(
            std::unique(component_vertices.begin(), component_vertices.end()),
            component_vertices.end());

        constexpr std::size_t kMaxConvexityPlaneTests = 10'000'000U;
        const bool bounded_cost = !component_vertices.empty() &&
            component.triangles.size() <=
                kMaxConvexityPlaneTests / component_vertices.size();
        if (bounded_cost) {
            const double scale = std::max({m.dx, m.dy, m.dz, 1.0});
            const double plane_tolerance = scale * 1e-7;
            bool all_vertices_on_or_inside_positive_winding =
                true;
            bool all_vertices_on_or_inside_negative_winding =
                true;
            for (const auto triangle_index : component.triangles) {
                const auto& triangle = g.triangles[triangle_index];
                const Vec3d& a = g.vertices[triangle.i0];
                const Vec3d& b = g.vertices[triangle.i1];
                const Vec3d& d = g.vertices[triangle.i2];
                const Vec3d normal = cross(subtract(b, a), subtract(d, a));
                const double normal_length = length(normal);
                if (!std::isfinite(normal_length) ||
                    normal_length <= kGeometryEpsilon) {
                    all_vertices_on_or_inside_positive_winding = false;
                    all_vertices_on_or_inside_negative_winding = false;
                    break;
                }
                const Vec3d unit_normal{
                    normal.x / normal_length,
                    normal.y / normal_length,
                    normal.z / normal_length
                };
                for (const std::uint32_t vertex_index : component_vertices) {
                    const double signed_distance = dot(
                        unit_normal, subtract(g.vertices[vertex_index], a));
                    if (!std::isfinite(signed_distance)) {
                        all_vertices_on_or_inside_positive_winding = false;
                        all_vertices_on_or_inside_negative_winding = false;
                        break;
                    }
                    if (signed_distance > plane_tolerance)
                        all_vertices_on_or_inside_positive_winding = false;
                    if (signed_distance < -plane_tolerance)
                        all_vertices_on_or_inside_negative_winding = false;
                }
                if (!all_vertices_on_or_inside_positive_winding &&
                    !all_vertices_on_or_inside_negative_winding) break;
            }
            m.convex = all_vertices_on_or_inside_positive_winding ||
                       all_vertices_on_or_inside_negative_winding;
        }
    }

    const double aabb_volume = m.dx * m.dy * m.dz;
    if (m.closed && aabb_volume > kGeometryEpsilon) {
        m.fill_ratio = m.volume / aabb_volume;
    }
    if (m.closed && m.area > kGeometryEpsilon) {
        constexpr double pi = 3.14159265358979323846;
        m.sphericity = 36.0 * pi * m.volume * m.volume /
                       (m.area * m.area * m.area);
    }
    return m;
}

bool readback_matches(const col::ColModel& source, const col::ColModel& decoded,
                      double allowed_error) {
    if (source.model_id != decoded.model_id || source.format != decoded.format ||
        source.spheres.size() != decoded.spheres.size() ||
        source.boxes.size() != decoded.boxes.size() ||
        source.vertices.size() != decoded.vertices.size() ||
        source.faces.size() != decoded.faces.size()) return false;

    for (std::size_t i = 0; i < source.vertices.size(); ++i) {
        const auto& a = source.vertices[i];
        const auto& b = decoded.vertices[i];
        const double dx = a.x-b.x, dy = a.y-b.y, dz = a.z-b.z;
        if (std::sqrt(dx*dx + dy*dy + dz*dz) > allowed_error + 1e-12) return false;
    }
    for (std::size_t i = 0; i < source.faces.size(); ++i) {
        const auto& a = source.faces[i];
        const auto& b = decoded.faces[i];
        if (a.a != b.a || a.b != b.b || a.c != b.c ||
            a.surface.material != b.surface.material ||
            a.surface.light != b.surface.light) return false;
    }
    for (std::size_t i = 0; i < source.spheres.size(); ++i) {
        const auto& a = source.spheres[i];
        const auto& b = decoded.spheres[i];
        if (a.center.x != b.center.x || a.center.y != b.center.y ||
            a.center.z != b.center.z || a.radius != b.radius ||
            a.surface.material != b.surface.material ||
            a.surface.flag != b.surface.flag ||
            a.surface.brightness != b.surface.brightness ||
            a.surface.light != b.surface.light) return false;
    }
    for (std::size_t i = 0; i < source.boxes.size(); ++i) {
        const auto& a = source.boxes[i];
        const auto& b = decoded.boxes[i];
        if (a.min.x != b.min.x || a.min.y != b.min.y || a.min.z != b.min.z ||
            a.max.x != b.max.x || a.max.y != b.max.y || a.max.z != b.max.z ||
            a.surface.material != b.surface.material ||
            a.surface.flag != b.surface.flag ||
            a.surface.brightness != b.surface.brightness ||
            a.surface.light != b.surface.light) return false;
    }
    return true;
}

void append_mesh_faces(const CanonicalGeometry& g, const ComponentBucket& component,
                       std::vector<std::uint32_t>& remap, col::ColModel& model,
                       const BasicCollisionConfig& config,
                       BasicCollisionResult& result) {
    for (const auto ti : component.triangles) {
        const auto& tri = g.triangles[ti];
        const std::uint32_t src[3] = {tri.i0, tri.i1, tri.i2};
        for (const auto index : src) {
            if (remap[index] != std::numeric_limits<std::uint32_t>::max()) continue;
            if (model.vertices.size() >= 65535u) {
                add_error(result.diagnostics, "ERR_COLGEN_VERT_CAP",
                    "Mesh exceeds the COL 16-bit vertex-index capacity",
                    ErrorSeverity::Error, "Reduce mesh complexity or split the collision model");
                return;
            }
            remap[index] = static_cast<std::uint32_t>(model.vertices.size());
            model.vertices.push_back(g.vertices[index]);
        }
        const std::uint32_t renderware_material = ti < g.triangle_material_indices.size()
            ? g.triangle_material_indices[ti] : 0U;
        const MaterialRef* material_ref = renderware_material < g.materials.size()
            ? &g.materials[renderware_material] : nullptr;
        const auto physical_surface = resolve_gta_physical_surface(
            renderware_material, config.surface_classification,
            material_ref != nullptr ? material_ref->texture_name : std::string_view{},
            material_ref != nullptr ? material_ref->texture_mask_name : std::string_view{});
        const auto mat8 = static_cast<std::uint8_t>(physical_surface);
        model.faces.push_back({
            static_cast<std::uint16_t>(remap[tri.i0]),
            static_cast<std::uint16_t>(remap[tri.i1]),
            static_cast<std::uint16_t>(remap[tri.i2]),
            {mat8, 0u, 0u, 0u}
        });
        ++result.generated_faces;
    }
}

}  // namespace

BasicCollisionResult generate_basic_collision(
    const CanonicalGeometry& geometry, const BasicCollisionConfig& config) {
    BasicCollisionResult result{};
    result.diagnostics.level = ValidationLevel::L2_GeometricIntegrity;
    result.diagnostics.status = ValidationStatus::Invalid;

    if (geometry.geometry_kind != GeometryKind::StandardGeometry) {
        result.diagnostics.status = ValidationStatus::Unsupported;
        add_error(result.diagnostics, "ERR_COLGEN_UNSUPPORTED_INPUT",
            "Only reconstructed StandardGeometry can produce static collision",
            ErrorSeverity::Error, "Provide static StandardGeometry from the reconstruction stage");
        return result;
    }
    if (geometry.validation_status == ValidationStatus::Invalid ||
        geometry.validation_status == ValidationStatus::Unsupported) {
        result.diagnostics.status = geometry.validation_status;
        add_error(result.diagnostics, "ERR_COLGEN_UNVERIFIED_GEOMETRY",
            "Canonical geometry is not in a valid reconstruction state",
            ErrorSeverity::Error, "Resolve reconstruction errors before collision generation");
        return result;
    }
    if (geometry.vertices.empty() || geometry.triangles.empty()) {
        add_error(result.diagnostics, "ERR_COLGEN_EMPTY_INPUT",
            "Reconstructed geometry contains no vertices or triangles",
            ErrorSeverity::Error, "Run geometry reconstruction on a non-empty indexed mesh");
        return result;
    }
    if ((!geometry.triangle_component_ids.empty() &&
         geometry.triangle_component_ids.size() != geometry.triangles.size()) ||
        (!geometry.triangle_material_indices.empty() &&
         geometry.triangle_material_indices.size() != geometry.triangles.size())) {
        add_error(result.diagnostics, "ERR_COLGEN_METADATA_COUNT",
            "Per-triangle metadata count does not match the triangle count",
            ErrorSeverity::Error, "Re-run reconstruction and preserve aligned triangle metadata");
        return result;
    }
    std::string surface_config_error;
    if (!validate_surface_classification_config(config.surface_classification, &surface_config_error)) {
        add_error(result.diagnostics, "ERR_COLGEN_SURFACE_CLASSIFICATION",
            surface_config_error, ErrorSeverity::Error,
            "Use unique RenderWare material keys and valid GTA SA surfinfo.dat IDs.");
        return result;
    }

    if (!std::isfinite(config.box_volume_fill_min) ||
        config.box_volume_fill_min < 0.0 || config.box_volume_fill_min > 1.0 ||
        !std::isfinite(config.sphere_aspect_ratio_max) ||
        config.sphere_aspect_ratio_max < 1.0 ||
        !std::isfinite(config.max_quantization_error_eq) ||
        config.max_quantization_error_eq < 0.0) {
        add_error(result.diagnostics, "ERR_COLGEN_CONFIG",
            "Primitive-selection or quantization configuration is outside its valid range",
            ErrorSeverity::Error, "Use finite thresholds: box fill [0,1], sphere aspect >=1, E_q >=0");
        return result;
    }

    for (const auto& vertex : geometry.vertices) {
        if (!finite(vertex)) {
            add_error(result.diagnostics, "ERR_COLGEN_NONFINITE_VERTEX",
                "Canonical geometry contains a non-finite vertex",
                ErrorSeverity::Error, "Reject or repair non-finite source coordinates");
            return result;
        }
    }

    result.structural_analysis = spatial::analyze_structural_geometry(geometry);
    if (!result.structural_analysis.ok) {
        result.diagnostics.errors.insert(result.diagnostics.errors.end(),
            result.structural_analysis.diagnostics.errors.begin(),
            result.structural_analysis.diagnostics.errors.end());
        result.diagnostics.level = result.structural_analysis.diagnostics.level;
        result.diagnostics.status = result.structural_analysis.diagnostics.status;
        return result;
    }

    const std::vector<std::uint32_t> edge_components = edge_connected_components(geometry);
    std::map<std::uint32_t, ComponentBucket> components;
    for (std::size_t i = 0; i < geometry.triangles.size(); ++i) {
        const auto& tri = geometry.triangles[i];
        if (tri.i0 >= geometry.vertices.size() || tri.i1 >= geometry.vertices.size() ||
            tri.i2 >= geometry.vertices.size()) {
            add_error(result.diagnostics, "ERR_COLGEN_BAD_INDEX",
                "Triangle index is outside the canonical vertex array",
                ErrorSeverity::Error, "Re-run geometry reconstruction and inspect source indices");
            return result;
        }
        if (tri.i0 == tri.i1 || tri.i1 == tri.i2 || tri.i2 == tri.i0 ||
            length(cross(subtract(geometry.vertices[tri.i1], geometry.vertices[tri.i0]),
                         subtract(geometry.vertices[tri.i2], geometry.vertices[tri.i0]))) <=
                kGeometryEpsilon) {
            add_error(result.diagnostics, "ERR_COLGEN_DEGENERATE_TRIANGLE",
                "Canonical input contains a degenerate or zero-area triangle",
                ErrorSeverity::Error, "Re-run geometry reconstruction before collision generation");
            return result;
        }
        const std::uint32_t id = edge_components[i];
        auto& bucket = components[id];
        bucket.id = id;
        bucket.triangles.push_back(static_cast<std::uint32_t>(i));
        expand(bucket.bounds, geometry.vertices[tri.i0]);
        expand(bucket.bounds, geometry.vertices[tri.i1]);
        expand(bucket.bounds, geometry.vertices[tri.i2]);
    }

    col::ColModel model{};
    model.model_name = geometry.model_name.empty() ? "colgen_model" : geometry.model_name;
    model.model_id = config.model_id;
    model.format = config.target_format;

    Aabb3d overall{};
    std::vector<std::uint32_t> vertex_remap(
        geometry.vertices.size(), std::numeric_limits<std::uint32_t>::max());
    // M3 metadata has no source-shell identity, so remain fail-closed for
    // those inherited openings. New structural features carry stable
    // edge-connected surface IDs and only protect their matching component.
    bool protect_all_components = !geometry.topology.protected_openings.empty();
    std::set<std::uint32_t> protected_surface_components;
    for (const auto& feature : result.structural_analysis.protected_regions) {
        if (feature.surface_component_ids.empty()) {
            protect_all_components = true;
        } else {
            protected_surface_components.insert(
                feature.surface_component_ids.begin(), feature.surface_component_ids.end());
        }
    }
    const bool has_protected_openings =
        protect_all_components || !protected_surface_components.empty();

    for (const auto& entry : components) {
        const auto& component = entry.second;
        merge(overall, component.bounds);
        const auto metrics = measure_component(geometry, component);

        // A sphere/box carries one physical surface value. It is only safe when
        // every source face in this connected shell resolves to the same GTA
        // surface; otherwise preserve per-face material mapping in the mesh.
        bool has_component_surface = false;
        bool uniform_component_surface = true;
        GtaPhysicalSurfaceId component_surface = config.surface_classification.default_surface;
        for (const std::uint32_t triangle_index : component.triangles) {
            const std::uint32_t rw_material = triangle_index < geometry.triangle_material_indices.size()
                ? geometry.triangle_material_indices[triangle_index] : 0U;
            const MaterialRef* material_ref = rw_material < geometry.materials.size()
                ? &geometry.materials[rw_material] : nullptr;
            const GtaPhysicalSurfaceId face_surface = resolve_gta_physical_surface(
                rw_material, config.surface_classification,
                material_ref != nullptr ? material_ref->texture_name : std::string_view{},
                material_ref != nullptr ? material_ref->texture_mask_name : std::string_view{});
            if (!has_component_surface) {
                component_surface = face_surface;
                has_component_surface = true;
            } else if (face_surface != component_surface) {
                uniform_component_surface = false;
                break;
            }
        }

        const bool can_sphere = config.allow_sphere_primitives && metrics.closed &&
            metrics.convex &&
            metrics.aspect_ratio <= config.sphere_aspect_ratio_max &&
            metrics.sphericity >= 0.80;
        const bool can_box = config.allow_box_primitives && metrics.closed &&
            metrics.convex &&
            metrics.dx > kGeometryEpsilon && metrics.dy > kGeometryEpsilon &&
            metrics.dz > kGeometryEpsilon &&
            metrics.fill_ratio >= config.box_volume_fill_min;

        // Only the connected shell that owns a detected aperture is forced
        // to mesh mode. Unrelated closed/convex shells may still use a primitive.
        const bool component_protected = protect_all_components ||
            protected_surface_components.count(component.id) != 0U;
        if (component_protected || !metrics.closed || !uniform_component_surface) {
            if (config.allow_mesh_faces) {
                append_mesh_faces(geometry, component, vertex_remap, model, config, result);
                if (!result.diagnostics.errors.empty() &&
                    result.diagnostics.errors.back().severity == ErrorSeverity::Error) return result;
            }
            continue;
        }

        if (can_sphere && (!can_box || metrics.sphericity >= 0.92)) {
            const Vec3d center{
                (component.bounds.min.x + component.bounds.max.x) * 0.5,
                (component.bounds.min.y + component.bounds.max.y) * 0.5,
                (component.bounds.min.z + component.bounds.max.z) * 0.5
            };
            double radius = 0.0;
            for (const auto ti : component.triangles) {
                const auto& tri = geometry.triangles[ti];
                for (const auto index : {tri.i0, tri.i1, tri.i2}) {
                    radius = std::max(radius, length(subtract(geometry.vertices[index], center)));
                }
            }
            // The COL model bounds must contain the whole collision sphere,
            // not merely the source mesh AABB. A sphere around an icosphere or
            // other rounded shell can extend beyond each source-axis bound.
            expand(overall, {center.x - radius, center.y - radius, center.z - radius});
            expand(overall, {center.x + radius, center.y + radius, center.z + radius});
            model.spheres.push_back({
                {static_cast<float>(center.x), static_cast<float>(center.y), static_cast<float>(center.z)},
                static_cast<float>(radius),
                {static_cast<std::uint8_t>(component_surface), 0u, 0u, 0u}
            });
            ++result.generated_spheres;
        } else if (can_box) {
            model.boxes.push_back({
                {static_cast<float>(component.bounds.min.x), static_cast<float>(component.bounds.min.y), static_cast<float>(component.bounds.min.z)},
                {static_cast<float>(component.bounds.max.x), static_cast<float>(component.bounds.max.y), static_cast<float>(component.bounds.max.z)},
                {static_cast<std::uint8_t>(component_surface), 0u, 0u, 0u}
            });
            ++result.generated_boxes;
        } else if (config.allow_mesh_faces) {
            append_mesh_faces(geometry, component, vertex_remap, model, config, result);
            if (!result.diagnostics.errors.empty() &&
                result.diagnostics.errors.back().severity == ErrorSeverity::Error) return result;
        }
    }

    if (result.generated_spheres == 0u && result.generated_boxes == 0u &&
        result.generated_faces == 0u) {
        add_error(result.diagnostics, "ERR_COLGEN_NO_PRIMITIVES",
            "No collision primitives were generated under the active configuration",
            ErrorSeverity::Error, "Enable mesh faces or a suitable primitive representation");
        return result;
    }
    if (model.faces.size() > kMaxColRecords || model.spheres.size() > kMaxColRecords ||
        model.boxes.size() > kMaxColRecords) {
        add_error(result.diagnostics, "ERR_COLGEN_RECORD_CAP",
            "Generated primitive count exceeds the codec record limit",
            ErrorSeverity::Error, "Split the collision model into smaller pieces");
        return result;
    }

    if (overall.valid) {
        // Decoded COL vertices can move by half a quantization step per axis.
        // Expand both the AABB and sphere so read-back containment remains valid.
        const double guard = 0.5 / col::COL_VERTEX_QUANT_SCALE + 1e-4;
        model.bounds_min = {
            static_cast<float>(overall.min.x - guard),
            static_cast<float>(overall.min.y - guard),
            static_cast<float>(overall.min.z - guard)
        };
        model.bounds_max = {
            static_cast<float>(overall.max.x + guard),
            static_cast<float>(overall.max.y + guard),
            static_cast<float>(overall.max.z + guard)
        };
        const Vec3d center{
            (overall.min.x + overall.max.x) * 0.5,
            (overall.min.y + overall.max.y) * 0.5,
            (overall.min.z + overall.max.z) * 0.5
        };
        model.bounds_center = {static_cast<float>(center.x), static_cast<float>(center.y), static_cast<float>(center.z)};
        const Vec3d half{
            (overall.max.x - overall.min.x) * 0.5 + guard,
            (overall.max.y - overall.min.y) * 0.5 + guard,
            (overall.max.z - overall.min.z) * 0.5 + guard
        };
        model.bounds_radius = static_cast<float>(length(half) + 1e-4);
    }

    result.structural_validation =
        spatial::validate_collision_against_negative_space(
            result.structural_analysis.protected_regions, model);
    if (!result.structural_validation.passed) {
        result.diagnostics.errors.insert(result.diagnostics.errors.end(),
            result.structural_validation.diagnostics.errors.begin(),
            result.structural_validation.diagnostics.errors.end());
        result.diagnostics.level = result.structural_validation.diagnostics.level;
        result.diagnostics.status = result.structural_validation.diagnostics.status;
        return result;
    }
    result.diagnostics.errors.insert(result.diagnostics.errors.end(),
        result.structural_analysis.diagnostics.errors.begin(),
        result.structural_analysis.diagnostics.errors.end());

    col::ColWriteConfig write_config{};
    write_config.target_format = config.target_format;
    write_config.max_quantization_error_eq = config.max_quantization_error_eq;
    write_config.allow_experimental_col4 = config.allow_experimental_col4;
    write_config.run_readback_validation = true;
    result.serialized = col::write_col_model(model, write_config);
    if (!result.serialized.ok) {
        result.diagnostics.errors.insert(result.diagnostics.errors.end(),
            result.serialized.diagnostics.errors.begin(), result.serialized.diagnostics.errors.end());
        result.diagnostics.level = result.serialized.diagnostics.level;
        result.diagnostics.status = result.serialized.diagnostics.status;
        return result;
    }

    const auto readback = col::read_col_buffer(
        result.serialized.bytes.data(), result.serialized.bytes.size());
    if (!readback.ok ||
        !readback_matches(model, readback.model, config.max_quantization_error_eq)) {
        add_error(result.diagnostics, "ERR_COLGEN_READBACK_MISMATCH",
            "COL read-back did not reproduce the generated primitive record counts",
            ErrorSeverity::Critical, "Inspect COL codec layout and generated section counts");
        result.diagnostics.status = ValidationStatus::Invalid;
        return result;
    }

    result.col_model = std::move(model);
    result.ok = true;
    result.diagnostics.level = ValidationLevel::L4_NumericalAccuracy;
    result.diagnostics.status = result.serialized.diagnostics.status;
    result.diagnostics.errors.insert(result.diagnostics.errors.end(),
        result.serialized.diagnostics.errors.begin(), result.serialized.diagnostics.errors.end());
    const bool has_warning = std::any_of(result.diagnostics.errors.begin(),
        result.diagnostics.errors.end(), [](const EngineError& error) {
            return error.severity == ErrorSeverity::Warning;
        });
    if (has_warning && result.diagnostics.status == ValidationStatus::Valid)
        result.diagnostics.status = ValidationStatus::ValidWithWarnings;
    if (has_protected_openings) {
        add_error(result.diagnostics, "WARN_COLGEN_OPENINGS_PRESERVED_AS_MESH",
            "Collision components containing protected openings were preserved as triangle meshes",
            ErrorSeverity::Warning, "Unrelated closed convex components may still use primitives; aperture-owning components remain mesh");
        if (result.diagnostics.status == ValidationStatus::Valid)
            result.diagnostics.status = ValidationStatus::ValidWithWarnings;
    }
    return result;
}

}  // namespace colgen::col_geom
