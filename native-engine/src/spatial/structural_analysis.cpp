#include "colgen/structural_analysis.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace colgen::spatial {
namespace {

constexpr double kGeometryEpsilon = 1e-10;
constexpr double kContainmentEpsilon = 1e-8;

struct EdgeKey {
    std::uint32_t owner = 0;
    std::uint32_t a = 0;
    std::uint32_t b = 0;

    bool operator<(const EdgeKey& other) const noexcept {
        if (owner != other.owner) return owner < other.owner;
        return a != other.a ? a < other.a : b < other.b;
    }
};

using BoundaryVertexKey = std::pair<std::uint32_t, std::uint32_t>;

struct EdgeUse {
    std::uint32_t count = 0;
    std::set<std::uint32_t> component_ids;
    std::vector<std::uint32_t> triangle_indices;
};

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
};

struct PlaneFrame {
    Vec3d origin{};
    Vec3d normal{};
    Vec3d u{};
    Vec3d v{};
};

struct BoundaryLoop {
    std::vector<std::uint32_t> indices;
    std::vector<Vec3d> points;
    std::vector<std::uint32_t> component_ids;
    std::vector<std::uint32_t> surface_component_ids;
    std::vector<Vec2> polygon;
    Aabb3d bounds{};
    PlaneFrame frame{};
    Vec3d centroid{};
    double area = 0.0;
    double span_u = 0.0;
    double span_v = 0.0;
    double min_clearance = 0.0;
};

void add_error(
    DiagnosticLog& diag,
    const std::string& id,
    const std::string& cause,
    ErrorSeverity severity,
    const std::string& recommendation
) {
    diag.errors.push_back(EngineError{
        id,
        "03. Spatial Analysis Engine",
        cause,
        severity,
        recommendation
    });
}

void add_fact(std::vector<GeometricFact>& facts, const std::string& id,
              const std::string& description) {
    facts.push_back(GeometricFact{id, description});
}

bool finite(const Vec3d& p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

Vec3d add(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

Vec3d subtract(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

Vec3d multiply(const Vec3d& v, double s) noexcept {
    return {v.x * s, v.y * s, v.z * s};
}

double dot(const Vec3d& a, const Vec3d& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

Vec3d cross(const Vec3d& a, const Vec3d& b) noexcept {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x
    };
}

double length(const Vec3d& v) noexcept {
    return std::sqrt(dot(v, v));
}

Vec3d normalized(const Vec3d& v) noexcept {
    const double n = length(v);
    return n > kGeometryEpsilon ? multiply(v, 1.0 / n) : Vec3d{};
}

void expand_aabb(Aabb3d& box, const Vec3d& p) noexcept {
    if (!box.valid) {
        box.min = p;
        box.max = p;
        box.valid = true;
        return;
    }
    box.min.x = std::min(box.min.x, p.x);
    box.min.y = std::min(box.min.y, p.y);
    box.min.z = std::min(box.min.z, p.z);
    box.max.x = std::max(box.max.x, p.x);
    box.max.y = std::max(box.max.y, p.y);
    box.max.z = std::max(box.max.z, p.z);
}

double cross2(const Vec2& a, const Vec2& b, const Vec2& c) noexcept {
    return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
}

double distance2(const Vec2& a, const Vec2& b) noexcept {
    const double dx = a.x - b.x;
    const double dy = a.y - b.y;
    return dx * dx + dy * dy;
}

double minimum_polygon_width(const std::vector<Vec2>& polygon) noexcept {
    if (polygon.size() < 3u) return 0.0;
    double minimum_width = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Vec2& a = polygon[i];
        const Vec2& b = polygon[(i + 1u) % polygon.size()];
        const double dx = b.x - a.x;
        const double dy = b.y - a.y;
        const double edge_length = std::sqrt(dx * dx + dy * dy);
        if (edge_length <= kGeometryEpsilon) continue;
        const double nx = -dy / edge_length;
        const double ny = dx / edge_length;
        double min_projection = std::numeric_limits<double>::infinity();
        double max_projection = -std::numeric_limits<double>::infinity();
        for (const auto& point : polygon) {
            const double projection = point.x * nx + point.y * ny;
            min_projection = std::min(min_projection, projection);
            max_projection = std::max(max_projection, projection);
        }
        minimum_width = std::min(minimum_width, max_projection - min_projection);
    }
    return std::isfinite(minimum_width) ? minimum_width : 0.0;
}


PlaneFrame make_plane_frame(const std::vector<Vec3d>& points,
                            const Vec3d& normal_hint = {}) {
    PlaneFrame frame{};
    if (points.empty()) return frame;
    frame.origin = points.front();

    Vec3d normal = normal_hint;
    if (length(normal) <= kGeometryEpsilon && points.size() >= 3u) {
        Vec3d area_vector{};
        for (std::size_t i = 0; i < points.size(); ++i) {
            const Vec3d a = subtract(points[i], frame.origin);
            const Vec3d b = subtract(points[(i + 1u) % points.size()], frame.origin);
            area_vector = add(area_vector, cross(a, b));
        }
        normal = area_vector;
    }
    frame.normal = normalized(normal);
    if (length(frame.normal) <= kGeometryEpsilon) return frame;

    const double ax = std::fabs(frame.normal.x);
    const double ay = std::fabs(frame.normal.y);
    const double az = std::fabs(frame.normal.z);
    const Vec3d reference = ax <= ay && ax <= az ? Vec3d{1.0, 0.0, 0.0}
        : (ay <= az ? Vec3d{0.0, 1.0, 0.0} : Vec3d{0.0, 0.0, 1.0});
    frame.u = normalized(cross(reference, frame.normal));
    frame.v = normalized(cross(frame.normal, frame.u));
    return frame;
}

Vec2 project(const PlaneFrame& frame, const Vec3d& p) noexcept {
    const Vec3d relative = subtract(p, frame.origin);
    return {dot(relative, frame.u), dot(relative, frame.v)};
}

double signed_plane_distance(const PlaneFrame& frame, const Vec3d& p) noexcept {
    return dot(subtract(p, frame.origin), frame.normal);
}

bool point_on_segment(const Vec2& p, const Vec2& a, const Vec2& b,
                      double epsilon = kContainmentEpsilon) noexcept {
    if (std::fabs(cross2(a, b, p)) > epsilon) return false;
    const double min_x = std::min(a.x, b.x) - epsilon;
    const double max_x = std::max(a.x, b.x) + epsilon;
    const double min_y = std::min(a.y, b.y) - epsilon;
    const double max_y = std::max(a.y, b.y) + epsilon;
    return p.x >= min_x && p.x <= max_x && p.y >= min_y && p.y <= max_y;
}

bool point_in_polygon(const Vec2& p, const std::vector<Vec2>& polygon,
                      bool include_boundary) noexcept {
    if (polygon.size() < 3u) return false;
    bool inside = false;
    for (std::size_t i = 0, j = polygon.size() - 1u; i < polygon.size(); j = i++) {
        const Vec2& a = polygon[j];
        const Vec2& b = polygon[i];
        if (point_on_segment(p, a, b)) return include_boundary;
        const bool crosses = ((a.y > p.y) != (b.y > p.y)) &&
            (p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x);
        if (crosses) inside = !inside;
    }
    return inside;
}

Vec2 average_point(const std::vector<Vec2>& polygon) noexcept {
    Vec2 center{};
    if (polygon.empty()) return center;
    for (const auto& p : polygon) {
        center.x += p.x;
        center.y += p.y;
    }
    const double count = static_cast<double>(polygon.size());
    center.x /= count;
    center.y /= count;
    return center;
}

bool proper_segments_intersect(const Vec2& a, const Vec2& b,
                               const Vec2& c, const Vec2& d) noexcept {
    const double ab_c = cross2(a, b, c);
    const double ab_d = cross2(a, b, d);
    const double cd_a = cross2(c, d, a);
    const double cd_b = cross2(c, d, b);
    return ((ab_c > kContainmentEpsilon && ab_d < -kContainmentEpsilon) ||
            (ab_c < -kContainmentEpsilon && ab_d > kContainmentEpsilon)) &&
           ((cd_a > kContainmentEpsilon && cd_b < -kContainmentEpsilon) ||
            (cd_a < -kContainmentEpsilon && cd_b > kContainmentEpsilon));
}

bool polygons_overlap_positive(const std::vector<Vec2>& a,
                               const std::vector<Vec2>& b) noexcept {
    if (a.size() < 3u || b.size() < 3u) return false;
    for (const auto& p : a) {
        if (point_in_polygon(p, b, false)) return true;
    }
    for (const auto& p : b) {
        if (point_in_polygon(p, a, false)) return true;
    }
    if (point_in_polygon(average_point(a), b, false) ||
        point_in_polygon(average_point(b), a, false)) return true;

    for (std::size_t i = 0; i < a.size(); ++i) {
        const Vec2& a0 = a[i];
        const Vec2& a1 = a[(i + 1u) % a.size()];
        for (std::size_t j = 0; j < b.size(); ++j) {
            if (proper_segments_intersect(
                    a0, a1, b[j], b[(j + 1u) % b.size()])) return true;
        }
    }
    return false;
}

double distance_point_segment(const Vec2& p, const Vec2& a,
                              const Vec2& b) noexcept {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double denom = dx * dx + dy * dy;
    if (denom <= kGeometryEpsilon) return std::sqrt(distance2(p, a));
    const double t = std::clamp(
        ((p.x - a.x) * dx + (p.y - a.y) * dy) / denom, 0.0, 1.0);
    const Vec2 nearest{a.x + t * dx, a.y + t * dy};
    return std::sqrt(distance2(p, nearest));
}

double distance_point_polygon(const Vec2& p,
                              const std::vector<Vec2>& polygon) noexcept {
    if (point_in_polygon(p, polygon, true)) return 0.0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        best = std::min(best, distance_point_segment(
            p, polygon[i], polygon[(i + 1u) % polygon.size()]));
    }
    return best;
}

std::vector<Vec2> convex_hull(std::vector<Vec2> points) {
    std::sort(points.begin(), points.end(), [](const Vec2& a, const Vec2& b) {
        return a.x != b.x ? a.x < b.x : a.y < b.y;
    });
    points.erase(std::unique(points.begin(), points.end(), [](const Vec2& a, const Vec2& b) {
        return distance2(a, b) <= kContainmentEpsilon * kContainmentEpsilon;
    }), points.end());
    if (points.size() < 3u) return {};

    std::vector<Vec2> hull;
    hull.reserve(points.size() * 2u);
    for (const auto& p : points) {
        while (hull.size() >= 2u &&
               cross2(hull[hull.size() - 2u], hull.back(), p) <= kContainmentEpsilon) {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    const std::size_t lower_size = hull.size();
    for (std::size_t i = points.size() - 1u; i > 0u; --i) {
        const auto& p = points[i - 1u];
        while (hull.size() > lower_size &&
               cross2(hull[hull.size() - 2u], hull.back(), p) <= kContainmentEpsilon) {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    if (!hull.empty()) hull.pop_back();
    return hull.size() >= 3u ? hull : std::vector<Vec2>{};
}

std::string make_feature_id(std::size_t index_1based) {
    std::string digits = std::to_string(index_1based);
    if (digits.size() < 4u) digits.insert(0u, 4u - digits.size(), '0');
    return "NS_" + digits;
}

bool valid_config(const StructuralAnalysisConfig& config) noexcept {
    const double values[] = {
        config.min_opening_clearance,
        config.door_min_height,
        config.door_max_height,
        config.door_min_width,
        config.underpass_min_height,
        config.underpass_min_span,
        config.clearance_probe_margin,
        config.loop_planarity_tolerance
    };
    for (const double value : values) {
        if (!std::isfinite(value) || value < 0.0) return false;
    }
    return config.door_min_height <= config.door_max_height &&
           config.loop_planarity_tolerance > 0.0;
}

bool build_boundary_loop(const std::vector<std::uint32_t>& ordered_indices,
                         const CanonicalGeometry& geometry,
                         const std::set<std::uint32_t>& component_ids,
                         const std::set<std::uint32_t>& surface_component_ids,
                         double planarity_tolerance,
                         BoundaryLoop& loop) {
    if (ordered_indices.size() < 3u) return false;
    loop.indices = ordered_indices;
    loop.component_ids.assign(component_ids.begin(), component_ids.end());
    loop.surface_component_ids.assign(surface_component_ids.begin(), surface_component_ids.end());
    loop.points.reserve(ordered_indices.size());

    for (const auto index : ordered_indices) {
        if (index >= geometry.vertices.size() || !finite(geometry.vertices[index])) return false;
        const auto& point = geometry.vertices[index];
        loop.points.push_back(point);
        expand_aabb(loop.bounds, point);
    }

    loop.frame = make_plane_frame(loop.points);
    if (length(loop.frame.normal) <= kGeometryEpsilon) return false;

    double max_deviation = 0.0;
    for (const auto& point : loop.points) {
        max_deviation = std::max(
            max_deviation, std::fabs(signed_plane_distance(loop.frame, point)));
    }
    if (max_deviation > planarity_tolerance) return false;

    loop.polygon.reserve(loop.points.size());
    double min_u = std::numeric_limits<double>::infinity();
    double max_u = -std::numeric_limits<double>::infinity();
    double min_v = std::numeric_limits<double>::infinity();
    double max_v = -std::numeric_limits<double>::infinity();
    for (const auto& point : loop.points) {
        const Vec2 projected = project(loop.frame, point);
        loop.polygon.push_back(projected);
        min_u = std::min(min_u, projected.x);
        max_u = std::max(max_u, projected.x);
        min_v = std::min(min_v, projected.y);
        max_v = std::max(max_v, projected.y);
    }
    loop.span_u = max_u - min_u;
    loop.span_v = max_v - min_v;

    double twice_signed_area = 0.0;
    double centroid_u_numerator = 0.0;
    double centroid_v_numerator = 0.0;
    for (std::size_t i = 0; i < loop.polygon.size(); ++i) {
        const Vec2& a = loop.polygon[i];
        const Vec2& b = loop.polygon[(i + 1u) % loop.polygon.size()];
        const double term = a.x * b.y - b.x * a.y;
        twice_signed_area += term;
        centroid_u_numerator += (a.x + b.x) * term;
        centroid_v_numerator += (a.y + b.y) * term;
    }
    loop.area = std::fabs(twice_signed_area) * 0.5;
    if (loop.area <= kGeometryEpsilon ||
        loop.span_u <= kGeometryEpsilon || loop.span_v <= kGeometryEpsilon) return false;

    const double denominator = 3.0 * twice_signed_area;
    const Vec2 centroid2{
        centroid_u_numerator / denominator,
        centroid_v_numerator / denominator
    };
    loop.centroid = add(loop.frame.origin,
        add(multiply(loop.frame.u, centroid2.x), multiply(loop.frame.v, centroid2.y)));
    loop.min_clearance = minimum_polygon_width(loop.polygon);
    return finite(loop.centroid) && loop.min_clearance > kGeometryEpsilon;
}

bool loop_is_nested_inside(const BoundaryLoop& child,
                           const BoundaryLoop& parent,
                           double tolerance) noexcept {
    if (&child == &parent || parent.area <= child.area + kGeometryEpsilon) return false;
    // Nested contours on disconnected mesh islands do not prove a physical aperture.
    bool shares_surface_component = false;
    for (const auto id : child.surface_component_ids) {
        if (std::find(parent.surface_component_ids.begin(),
                      parent.surface_component_ids.end(), id) !=
            parent.surface_component_ids.end()) {
            shares_surface_component = true;
            break;
        }
    }
    if (!shares_surface_component) return false;
    if (std::fabs(dot(child.frame.normal, parent.frame.normal)) < 0.995) return false;
    if (std::fabs(signed_plane_distance(parent.frame, child.centroid)) > tolerance) return false;
    for (const auto& point : child.points) {
        if (!point_in_polygon(project(parent.frame, point), parent.polygon, false)) return false;
    }
    return true;
}

bool feature_frame(const NegativeSpaceFeature& feature,
                   PlaneFrame& frame,
                   std::vector<Vec2>& polygon) {
    if (feature.boundary_vertices.size() < 3u) return false;
    frame = make_plane_frame(feature.boundary_vertices, feature.plane_normal);
    if (length(frame.normal) <= kGeometryEpsilon) return false;
    polygon.clear();
    polygon.reserve(feature.boundary_vertices.size());
    for (const auto& point : feature.boundary_vertices) {
        if (!finite(point)) return false;
        polygon.push_back(project(frame, point));
    }
    return true;
}

bool box_blocks_polygon(const col::ColBox& box,
                        const PlaneFrame& frame,
                        const std::vector<Vec2>& opening,
                        double margin) {
    const double min_x = std::min(box.min.x, box.max.x);
    const double max_x = std::max(box.min.x, box.max.x);
    const double min_y = std::min(box.min.y, box.max.y);
    const double max_y = std::max(box.min.y, box.max.y);
    const double min_z = std::min(box.min.z, box.max.z);
    const double max_z = std::max(box.min.z, box.max.z);
    const std::array<Vec3d, 8> corners{{
        {min_x, min_y, min_z}, {max_x, min_y, min_z},
        {min_x, max_y, min_z}, {max_x, max_y, min_z},
        {min_x, min_y, max_z}, {max_x, min_y, max_z},
        {min_x, max_y, max_z}, {max_x, max_y, max_z}
    }};

    double min_distance = std::numeric_limits<double>::infinity();
    double max_distance = -std::numeric_limits<double>::infinity();
    std::vector<Vec2> projected;
    projected.reserve(corners.size());
    for (const auto& corner : corners) {
        const double distance = signed_plane_distance(frame, corner);
        min_distance = std::min(min_distance, distance);
        max_distance = std::max(max_distance, distance);
        projected.push_back(project(frame, corner));
    }
    if (min_distance > margin || max_distance < -margin) return false;
    const auto footprint = convex_hull(std::move(projected));
    return polygons_overlap_positive(opening, footprint);
}

bool sphere_blocks_polygon(const col::ColSphere& sphere,
                           const PlaneFrame& frame,
                           const std::vector<Vec2>& opening,
                           double margin) {
    if (!std::isfinite(sphere.radius) || sphere.radius < 0.0f ||
        !std::isfinite(sphere.center.x) || !std::isfinite(sphere.center.y) ||
        !std::isfinite(sphere.center.z)) return false;
    const Vec3d center{
        static_cast<double>(sphere.center.x),
        static_cast<double>(sphere.center.y),
        static_cast<double>(sphere.center.z)
    };
    const double signed_distance = std::fabs(signed_plane_distance(frame, center));
    const double radius = static_cast<double>(sphere.radius);
    if (signed_distance > radius + margin) return false;
    const double projected_radius = std::sqrt(std::max(
        0.0, radius * radius - signed_distance * signed_distance)) + margin;
    return distance_point_polygon(project(frame, center), opening) <=
           projected_radius + kContainmentEpsilon;
}

bool face_blocks_polygon(const Vec3d& a, const Vec3d& b, const Vec3d& c,
                         const PlaneFrame& frame,
                         const std::vector<Vec2>& opening,
                         double margin) {
    std::vector<Vec3d> clipped{a, b, c};

    // Clip the collision triangle to the aperture's +/- clearance slab. Testing
    // only its exact plane intersection misses faces that are close enough to
    // obstruct the opening under the configured probe margin.
    const auto clip_half_space = [&frame](
        const std::vector<Vec3d>& input, double limit, bool keep_less_equal) {
        std::vector<Vec3d> output;
        if (input.empty()) return output;
        output.reserve(input.size() + 2u);

        for (std::size_t i = 0; i < input.size(); ++i) {
            const Vec3d& current = input[i];
            const Vec3d& next = input[(i + 1u) % input.size()];
            const double current_distance = signed_plane_distance(frame, current);
            const double next_distance = signed_plane_distance(frame, next);
            const bool current_inside = keep_less_equal
                ? current_distance <= limit + kContainmentEpsilon
                : current_distance >= limit - kContainmentEpsilon;
            const bool next_inside = keep_less_equal
                ? next_distance <= limit + kContainmentEpsilon
                : next_distance >= limit - kContainmentEpsilon;

            if (current_inside != next_inside) {
                const double denominator = next_distance - current_distance;
                if (std::fabs(denominator) > kGeometryEpsilon) {
                    const double t = std::clamp(
                        (limit - current_distance) / denominator, 0.0, 1.0);
                    output.push_back(add(current, multiply(
                        subtract(next, current), t)));
                }
            }
            if (next_inside) output.push_back(next);
        }

        std::vector<Vec3d> deduplicated;
        deduplicated.reserve(output.size());
        for (const auto& point : output) {
            if (deduplicated.empty() ||
                length(subtract(deduplicated.back(), point)) > kContainmentEpsilon) {
                deduplicated.push_back(point);
            }
        }
        if (deduplicated.size() > 1u &&
            length(subtract(deduplicated.front(), deduplicated.back())) <=
                kContainmentEpsilon) {
            deduplicated.pop_back();
        }
        return deduplicated;
    };

    clipped = clip_half_space(clipped, margin, true);
    clipped = clip_half_space(clipped, -margin, false);
    if (clipped.size() < 3u) return false;

    std::vector<Vec2> projected;
    projected.reserve(clipped.size());
    for (const auto& point : clipped) projected.push_back(project(frame, point));
    const auto footprint = convex_hull(std::move(projected));
    return polygons_overlap_positive(opening, footprint);
}

void add_violation(NegativeSpaceValidationResult& result,
                   const NegativeSpaceFeature& feature,
                   const char* primitive_type,
                   std::size_t primitive_index,
                   const std::string& reason) {
    result.violations.push_back(NegativeSpaceViolation{
        feature.feature_id,
        primitive_type,
        static_cast<std::uint32_t>(primitive_index),
        reason
    });
}

}  // namespace

StructuralAnalysisResult analyze_structural_geometry(
    const CanonicalGeometry& geometry,
    const StructuralAnalysisConfig& config
) {
    StructuralAnalysisResult result{};
    result.diagnostics.level = ValidationLevel::L3_StructuralPreservation;
    result.diagnostics.status = ValidationStatus::Invalid;

    if (!valid_config(config)) {
        add_error(result.diagnostics, "ERR_SPATIAL_CONFIG",
            "Structural analysis configuration contains invalid or non-finite thresholds",
            ErrorSeverity::Error,
            "Use finite non-negative thresholds and ensure door_min_height <= door_max_height");
        return result;
    }
    if (geometry.geometry_kind != GeometryKind::StandardGeometry) {
        result.diagnostics.status = ValidationStatus::Unsupported;
        add_error(result.diagnostics, "ERR_SPATIAL_UNSUPPORTED_GEOMETRY",
            "Structural analysis accepts reconstructed static StandardGeometry only",
            ErrorSeverity::Error,
            "Provide static StandardGeometry from the reconstruction stage");
        return result;
    }
    if (geometry.vertices.empty() || geometry.triangles.empty()) {
        add_error(result.diagnostics, "ERR_SPATIAL_EMPTY_INPUT",
            "Cannot perform structural analysis on empty geometry",
            ErrorSeverity::Error,
            "Provide reconstructed CanonicalGeometry with valid vertices and triangles");
        return result;
    }
    if (!geometry.triangle_component_ids.empty() &&
        geometry.triangle_component_ids.size() != geometry.triangles.size()) {
        add_error(result.diagnostics, "ERR_SPATIAL_COMPONENT_METADATA",
            "Triangle component metadata count does not match triangle count",
            ErrorSeverity::Error,
            "Re-run reconstruction and preserve aligned per-triangle component IDs");
        return result;
    }

    for (const auto& vertex : geometry.vertices) {
        if (!finite(vertex)) {
            add_error(result.diagnostics, "ERR_SPATIAL_NONFINITE_VERTEX",
                "Canonical geometry contains a non-finite vertex coordinate",
                ErrorSeverity::Error,
                "Reject or sanitize non-finite coordinates before structural analysis");
            return result;
        }
    }

    std::map<EdgeKey, EdgeUse> edge_map;
    for (std::size_t triangle_index = 0;
         triangle_index < geometry.triangles.size(); ++triangle_index) {
        const auto& triangle = geometry.triangles[triangle_index];
        const std::uint32_t indices[3] = {
            triangle.i0, triangle.i1, triangle.i2
        };
        if (indices[0] >= geometry.vertices.size() ||
            indices[1] >= geometry.vertices.size() ||
            indices[2] >= geometry.vertices.size() ||
            indices[0] == indices[1] || indices[1] == indices[2] ||
            indices[2] == indices[0]) {
            add_error(result.diagnostics, "ERR_SPATIAL_INVALID_TRIANGLE",
                "Triangle contains an out-of-range or repeated vertex index",
                ErrorSeverity::Error,
                "Re-run geometry reconstruction and remove invalid or degenerate triangles");
            return result;
        }
        const Vec3d ab = subtract(geometry.vertices[indices[1]], geometry.vertices[indices[0]]);
        const Vec3d ac = subtract(geometry.vertices[indices[2]], geometry.vertices[indices[0]]);
        if (length(cross(ab, ac)) <= kGeometryEpsilon) {
            add_error(result.diagnostics, "ERR_SPATIAL_DEGENERATE_TRIANGLE",
                "Triangle has zero or near-zero geometric area",
                ErrorSeverity::Error,
                "Remove degenerate triangles before spatial analysis");
            return result;
        }

        const std::uint32_t component_id = geometry.triangle_component_ids.empty()
            ? 0u : geometry.triangle_component_ids[triangle_index];
        const std::uint32_t from[3] = {indices[0], indices[1], indices[2]};
        const std::uint32_t to[3] = {indices[1], indices[2], indices[0]};
        for (std::size_t edge_index = 0; edge_index < 3u; ++edge_index) {
            const EdgeKey key{
                component_id,
                std::min(from[edge_index], to[edge_index]),
                std::max(from[edge_index], to[edge_index])
            };
            auto& use = edge_map[key];
            ++use.count;
            use.component_ids.insert(component_id);
            use.triangle_indices.push_back(static_cast<std::uint32_t>(triangle_index));
        }
    }

    // Derive edge-connected triangle components independently of Atomic IDs.
    std::vector<std::uint32_t> triangle_parent(geometry.triangles.size());
    for (std::size_t i = 0; i < triangle_parent.size(); ++i)
        triangle_parent[i] = static_cast<std::uint32_t>(i);
    const auto triangle_root = [&triangle_parent](std::uint32_t index) {
        while (triangle_parent[index] != index) {
            triangle_parent[index] = triangle_parent[triangle_parent[index]];
            index = triangle_parent[index];
        }
        return index;
    };
    for (const auto& entry : edge_map) {
        const auto& incident = entry.second.triangle_indices;
        if (incident.size() < 2u) continue;
        // Do not join triangles that only share indices across different
        // Geometry/Atomic ownership domains. This mirrors collision-component
        // construction and keeps provenance boundaries intact.
        std::map<std::uint32_t, std::uint32_t> first_by_owner;
        for (const std::uint32_t triangle_index : incident) {
            const std::uint32_t owner = geometry.triangle_component_ids.empty()
                ? 0U : geometry.triangle_component_ids[triangle_index];
            const auto inserted = first_by_owner.emplace(owner, triangle_index);
            if (!inserted.second) {
                const std::uint32_t first = triangle_root(inserted.first->second);
                const std::uint32_t other = triangle_root(triangle_index);
                if (first != other) triangle_parent[other] = first;
            }
        }
    }
    std::map<std::uint32_t, std::uint32_t> stable_surface_ids;
    for (std::size_t i = 0; i < triangle_parent.size(); ++i) {
        const std::uint32_t root = triangle_root(static_cast<std::uint32_t>(i));
        if (stable_surface_ids.find(root) == stable_surface_ids.end())
            stable_surface_ids.emplace(root, static_cast<std::uint32_t>(stable_surface_ids.size()));
    }

    // Boundary graph nodes include source Geometry/Atomic ownership.
    // Shared vertex indices across owners must not stitch independent shells.
    std::map<BoundaryVertexKey, std::set<BoundaryVertexKey>> adjacency;
    std::map<EdgeKey, std::set<std::uint32_t>> boundary_edge_components;
    std::map<EdgeKey, std::set<std::uint32_t>> boundary_edge_surface_components;
    std::uint32_t total_boundary_edges = 0u;
    std::uint32_t non_manifold_edges = 0u;
    for (const auto& entry : edge_map) {
        if (entry.second.count == 1u) {
            const BoundaryVertexKey a{entry.first.owner, entry.first.a};
            const BoundaryVertexKey b{entry.first.owner, entry.first.b};
            adjacency[a].insert(b);
            adjacency[b].insert(a);
            boundary_edge_components.emplace(entry.first, entry.second.component_ids);
            if (!entry.second.triangle_indices.empty()) {
                const auto root = triangle_root(entry.second.triangle_indices.front());
                boundary_edge_surface_components.emplace(
                    entry.first, std::set<std::uint32_t>{stable_surface_ids.at(root)});
            }
            ++total_boundary_edges;
        } else if (entry.second.count > 2u) {
            ++non_manifold_edges;
        }
    }

    std::set<BoundaryVertexKey> visited_vertices;
    std::vector<BoundaryLoop> loops;
    std::uint32_t non_cycle_boundary_components = 0u;

    for (const auto& entry : adjacency) {
        const BoundaryVertexKey start = entry.first;
        if (visited_vertices.count(start) != 0u) continue;

        std::vector<BoundaryVertexKey> stack{start};
        std::vector<BoundaryVertexKey> nodes;
        visited_vertices.insert(start);
        while (!stack.empty()) {
            const auto current = stack.back();
            stack.pop_back();
            nodes.push_back(current);
            for (const auto next : adjacency[current]) {
                if (visited_vertices.insert(next).second) stack.push_back(next);
            }
        }
        std::sort(nodes.begin(), nodes.end());

        bool is_cycle = nodes.size() >= 3u;
        std::set<std::uint32_t> component_ids;
        std::set<std::uint32_t> surface_component_ids;
        for (const auto& node : nodes) {
            const auto& neighbors = adjacency[node];
            if (neighbors.size() != 2u) is_cycle = false;
            for (const auto& neighbor : neighbors) {
                const EdgeKey key{
                    node.first,
                    std::min(node.second, neighbor.second),
                    std::max(node.second, neighbor.second)
                };
                const auto edge = boundary_edge_components.find(key);
                if (edge != boundary_edge_components.end()) {
                    component_ids.insert(edge->second.begin(), edge->second.end());
                }
                const auto surface_edge = boundary_edge_surface_components.find(key);
                if (surface_edge != boundary_edge_surface_components.end()) {
                    surface_component_ids.insert(
                        surface_edge->second.begin(), surface_edge->second.end());
                }
            }
        }
        if (!is_cycle) {
            ++non_cycle_boundary_components;
            continue;
        }

        std::vector<std::uint32_t> ordered;
        ordered.reserve(nodes.size());
        const BoundaryVertexKey first_neighbor = *adjacency[start].begin();
        BoundaryVertexKey previous = start;
        BoundaryVertexKey current = first_neighbor;
        ordered.push_back(start.second);
        while (current != start && ordered.size() <= nodes.size()) {
            ordered.push_back(current.second);
            const auto& neighbors = adjacency[current];
            const auto next = *neighbors.begin() == previous
                ? *std::next(neighbors.begin()) : *neighbors.begin();
            previous = current;
            current = next;
        }
        if (current != start || ordered.size() != nodes.size()) {
            ++non_cycle_boundary_components;
            continue;
        }

        BoundaryLoop loop{};
        if (!build_boundary_loop(ordered, geometry, component_ids,
                                 surface_component_ids,
                                 config.loop_planarity_tolerance, loop)) {
            ++non_cycle_boundary_components;
            continue;
        }
        loops.push_back(std::move(loop));
    }

    std::vector<NegativeSpaceFeature> features;
    for (std::size_t i = 0; i < loops.size(); ++i) {
        std::size_t nesting_depth = 0u;
        for (std::size_t j = 0; j < loops.size(); ++j) {
            if (i != j && loop_is_nested_inside(
                    loops[i], loops[j], config.loop_planarity_tolerance)) {
                ++nesting_depth;
            }
        }
        // An odd containment depth is an interior aperture; depth-zero contours
        // are ordinary exterior mesh boundaries and are not treated as openings.
        if ((nesting_depth % 2u) == 0u) continue;

        const auto& loop = loops[i];
        const double clearance = loop.min_clearance;
        if (clearance < config.min_opening_clearance) continue;

        NegativeSpaceFeature feature{};
        feature.bounds = loop.bounds;
        feature.centroid = loop.centroid;
        feature.plane_normal = loop.frame.normal;
        feature.span_x = loop.bounds.max.x - loop.bounds.min.x;
        feature.span_y = loop.bounds.max.y - loop.bounds.min.y;
        feature.span_z = loop.bounds.max.z - loop.bounds.min.z;
        feature.min_clearance = clearance;
        feature.projected_area = loop.area;
        feature.boundary_edge_count = static_cast<std::uint32_t>(loop.points.size());
        feature.connected_component_ids = loop.component_ids;
        feature.surface_component_ids = loop.surface_component_ids;
        feature.boundary_vertices = loop.points;
        feature.is_ambiguous = true;
        feature.validation_status = ValidationStatus::ValidWithWarnings;

        const double horizontal_span = std::max(feature.span_x, feature.span_y);
        const bool vertical_aperture = std::fabs(feature.plane_normal.z) < 0.5;
        if (vertical_aperture &&
            feature.span_z >= config.underpass_min_height &&
            horizontal_span >= config.underpass_min_span) {
            feature.kind = NegativeSpaceKind::BridgeUnderpassCandidate;
            feature.inference_confidence = 0.55;
            feature.uncertainty_note =
                "Large vertical aperture dimensions are consistent with an underpass, "
                "but geometry alone cannot distinguish a bridge, tunnel portal, or open facade.";
        } else if (vertical_aperture &&
                   feature.span_z >= config.door_min_height &&
                   feature.span_z <= config.door_max_height &&
                   horizontal_span >= config.door_min_width) {
            feature.kind = NegativeSpaceKind::DoorOpeningCandidate;
            feature.inference_confidence = 0.65;
            feature.uncertainty_note =
                "A vertical aperture matches the configured doorway dimensions; "
                "its functional use is not proven by geometry alone.";
        } else if (std::fabs(feature.plane_normal.z) >= 0.8) {
            feature.kind = NegativeSpaceKind::StructuralCavityCandidate;
            feature.inference_confidence = 0.40;
            feature.uncertainty_note =
                "A horizontal aperture may be a shaft, floor opening, or cavity boundary; "
                "depth and functional role are not established by this loop alone.";
        } else {
            feature.kind = NegativeSpaceKind::UnknownOpening;
            feature.inference_confidence = 0.35;
            feature.uncertainty_note =
                "A nested planar boundary loop is a geometric aperture; its semantic "
                "function cannot be determined from the mesh alone.";
        }

        feature.factual_summary =
            "Nested planar boundary loop; boundary_edges=" +
            std::to_string(feature.boundary_edge_count) +
            ", projected_area=" + std::to_string(feature.projected_area) +
            ", spans_xyz=(" + std::to_string(feature.span_x) + ", " +
            std::to_string(feature.span_y) + ", " +
            std::to_string(feature.span_z) + "), estimated_clearance=" +
            std::to_string(feature.min_clearance);
        features.push_back(std::move(feature));
    }

    // Preserve M3 opening metadata even when a boundary polygon is unavailable.
    for (const auto& inherited : geometry.topology.protected_openings) {
        const auto& bounds = inherited.bounds;
        const bool valid_bounds = bounds.valid && finite(bounds.min) && finite(bounds.max) &&
            bounds.min.x <= bounds.max.x && bounds.min.y <= bounds.max.y &&
            bounds.min.z <= bounds.max.z;
        if (!valid_bounds || !std::isfinite(inherited.min_clearance) ||
            inherited.min_clearance < 0.0) {
            add_error(result.diagnostics, "ERR_SPATIAL_INVALID_INHERITED_OPENING",
                "CanonicalGeometry contains invalid protected-opening metadata",
                ErrorSeverity::Error,
                "Repair the M3 ProtectedOpening bounds and clearance before structural validation");
            result.diagnostics.status = ValidationStatus::Invalid;
            return result;
        }

        const Vec3d inherited_center{
            (bounds.min.x + bounds.max.x) * 0.5,
            (bounds.min.y + bounds.max.y) * 0.5,
            (bounds.min.z + bounds.max.z) * 0.5
        };
        const auto duplicate = std::find_if(features.begin(), features.end(),
            [&bounds, &inherited_center](const NegativeSpaceFeature& candidate) {
                const double center_distance = length(subtract(candidate.centroid, inherited_center));
                const double bounds_delta =
                    std::fabs(candidate.bounds.min.x - bounds.min.x) +
                    std::fabs(candidate.bounds.min.y - bounds.min.y) +
                    std::fabs(candidate.bounds.min.z - bounds.min.z) +
                    std::fabs(candidate.bounds.max.x - bounds.max.x) +
                    std::fabs(candidate.bounds.max.y - bounds.max.y) +
                    std::fabs(candidate.bounds.max.z - bounds.max.z);
                return center_distance <= 1e-5 && bounds_delta <= 1e-5;
            });
        if (duplicate != features.end()) continue;

        NegativeSpaceFeature feature{};
        feature.kind = NegativeSpaceKind::UnknownOpening;
        feature.bounds = bounds;
        feature.centroid = inherited_center;
        feature.span_x = bounds.max.x - bounds.min.x;
        feature.span_y = bounds.max.y - bounds.min.y;
        feature.span_z = bounds.max.z - bounds.min.z;
        feature.min_clearance = inherited.min_clearance;
        feature.is_ambiguous = inherited.ambiguous;
        feature.inference_confidence = 0.40;
        feature.factual_summary =
            "Inherited M3 protected-opening metadata; polygonal boundary loop unavailable";
        feature.uncertainty_note =
            "Validation uses a conservative expanded AABB because M3 metadata does not "
            "include ordered boundary vertices.";
        feature.validation_status = inherited.status == ValidationStatus::Invalid
            ? ValidationStatus::ValidWithWarnings : inherited.status;
        features.push_back(std::move(feature));
    }

    std::sort(features.begin(), features.end(),
        [](const NegativeSpaceFeature& a, const NegativeSpaceFeature& b) {
            if (a.centroid.x != b.centroid.x) return a.centroid.x < b.centroid.x;
            if (a.centroid.y != b.centroid.y) return a.centroid.y < b.centroid.y;
            if (a.centroid.z != b.centroid.z) return a.centroid.z < b.centroid.z;
            if (a.min_clearance != b.min_clearance)
                return a.min_clearance < b.min_clearance;
            return a.boundary_edge_count < b.boundary_edge_count;
        });

    // Two similar, aligned apertures on parallel planes are a tunnel-passage
    // candidate. This remains inference: intervening free volume is not proven.
    for (std::size_t i = 0; i < features.size(); ++i) {
        for (std::size_t j = i + 1u; j < features.size(); ++j) {
            const auto& a = features[i];
            const auto& b = features[j];
            if (std::fabs(dot(a.plane_normal, b.plane_normal)) < 0.98) continue;
            const Vec3d delta = subtract(b.centroid, a.centroid);
            const double axial = std::fabs(dot(delta, a.plane_normal));
            const Vec3d lateral = subtract(delta,
                multiply(a.plane_normal, dot(delta, a.plane_normal)));
            const double lateral_distance = length(lateral);
            const double width_scale = std::max(a.min_clearance, b.min_clearance);
            const double width_difference = std::fabs(a.min_clearance - b.min_clearance);
            const double alignment_tolerance = std::max(0.15, width_scale * 0.15);
            const bool similar_spans =
                width_difference <= alignment_tolerance &&
                std::fabs(a.span_z - b.span_z) <=
                    std::max(0.25, std::max(a.span_z, b.span_z) * 0.15);
            if (axial >= config.underpass_min_span &&
                lateral_distance <= alignment_tolerance && similar_spans) {
                features[i].kind = NegativeSpaceKind::TunnelPassageCandidate;
                features[j].kind = NegativeSpaceKind::TunnelPassageCandidate;
                features[i].inference_confidence = 0.50;
                features[j].inference_confidence = 0.50;
                features[i].uncertainty_note =
                    "Aligned aperture pair on separated parallel planes suggests a tunnel passage; "
                    "continuity and traversable volume between portals are not verified.";
                features[j].uncertainty_note = features[i].uncertainty_note;
            }
        }
    }

    for (std::size_t i = 0; i < features.size(); ++i) {
        features[i].feature_id = make_feature_id(i + 1u);
        result.functional_inferences.push_back(FunctionalInference{
            features[i].feature_id,
            features[i].inference_confidence,
            features[i].uncertainty_note
        });
    }

    add_fact(result.geometric_facts, "total_boundary_edges",
             std::to_string(total_boundary_edges));
    add_fact(result.geometric_facts, "open_boundary_loop_count",
             std::to_string(loops.size()));
    add_fact(result.geometric_facts, "non_cycle_boundary_component_count",
             std::to_string(non_cycle_boundary_components));
    add_fact(result.geometric_facts, "non_manifold_edge_count",
             std::to_string(non_manifold_edges));
    add_fact(result.geometric_facts, "protected_negative_space_count",
             std::to_string(features.size()));

    result.protected_regions = std::move(features);
    result.diagnostics.facts = result.geometric_facts;
    result.diagnostics.inferences = result.functional_inferences;
    result.diagnostics.status = ValidationStatus::Valid;
    if (!result.protected_regions.empty() || non_cycle_boundary_components > 0u ||
        non_manifold_edges > 0u) {
        result.diagnostics.status = ValidationStatus::ValidWithWarnings;
        add_error(result.diagnostics, "WARN_NEG_SPACE_UNCERTAINTY",
            "Structural boundaries were detected; only nested planar loops are classified "
            "as protected apertures, while ambiguous chains and semantic roles remain uncertain",
            ErrorSeverity::Warning,
            "Preserve protected apertures and review ambiguous boundaries before primitive fitting");
    }
    result.ok = true;
    return result;
}

NegativeSpaceValidationResult validate_collision_against_negative_space(
    const std::vector<NegativeSpaceFeature>& protected_regions,
    const col::ColModel& collision_model,
    const StructuralAnalysisConfig& config
) {
    NegativeSpaceValidationResult result{};
    result.diagnostics.level = ValidationLevel::L3_StructuralPreservation;
    result.diagnostics.status = ValidationStatus::Valid;

    if (!valid_config(config)) {
        result.diagnostics.status = ValidationStatus::Invalid;
        add_error(result.diagnostics, "ERR_NEG_SPACE_CONFIG",
            "Negative-space validation configuration contains invalid thresholds",
            ErrorSeverity::Error,
            "Use finite non-negative thresholds and valid doorway dimensions");
        return result;
    }

    const double margin = config.clearance_probe_margin;
    for (const auto& feature : protected_regions) {
        PlaneFrame frame{};
        std::vector<Vec2> opening;
        const bool has_polygon = feature_frame(feature, frame, opening);

        for (std::size_t i = 0; i < collision_model.boxes.size(); ++i) {
            const auto& box = collision_model.boxes[i];
            const bool valid_box =
                std::isfinite(box.min.x) && std::isfinite(box.min.y) && std::isfinite(box.min.z) &&
                std::isfinite(box.max.x) && std::isfinite(box.max.y) && std::isfinite(box.max.z) &&
                box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z;
            if (!valid_box) {
                add_violation(result, feature, "BOX", i,
                    "Collision model contains an invalid box primitive");
                continue;
            }
            bool blocks = false;
            if (has_polygon) {
                blocks = box_blocks_polygon(box, frame, opening, margin);
            } else if (feature.bounds.valid) {
                blocks =
                    static_cast<double>(box.max.x) >= feature.bounds.min.x - margin &&
                    static_cast<double>(box.min.x) <= feature.bounds.max.x + margin &&
                    static_cast<double>(box.max.y) >= feature.bounds.min.y - margin &&
                    static_cast<double>(box.min.y) <= feature.bounds.max.y + margin &&
                    static_cast<double>(box.max.z) >= feature.bounds.min.z - margin &&
                    static_cast<double>(box.min.z) <= feature.bounds.max.z + margin;
            }
            if (blocks) {
                add_violation(result, feature, "BOX", i,
                    "Collision box intersects the protected aperture footprint");
            }
        }

        for (std::size_t i = 0; i < collision_model.spheres.size(); ++i) {
            const auto& sphere = collision_model.spheres[i];
            const bool valid_sphere =
                std::isfinite(sphere.center.x) && std::isfinite(sphere.center.y) &&
                std::isfinite(sphere.center.z) && std::isfinite(sphere.radius) &&
                sphere.radius >= 0.0f;
            if (!valid_sphere) {
                add_violation(result, feature, "SPHERE", i,
                    "Collision model contains an invalid sphere primitive");
                continue;
            }
            bool blocks = false;
            if (has_polygon) {
                blocks = sphere_blocks_polygon(sphere, frame, opening, margin);
            } else if (feature.bounds.valid) {
                const double cx = std::clamp(static_cast<double>(sphere.center.x),
                    feature.bounds.min.x, feature.bounds.max.x);
                const double cy = std::clamp(static_cast<double>(sphere.center.y),
                    feature.bounds.min.y, feature.bounds.max.y);
                const double cz = std::clamp(static_cast<double>(sphere.center.z),
                    feature.bounds.min.z, feature.bounds.max.z);
                const double dx = static_cast<double>(sphere.center.x) - cx;
                const double dy = static_cast<double>(sphere.center.y) - cy;
                const double dz = static_cast<double>(sphere.center.z) - cz;
                const double radius = static_cast<double>(sphere.radius) + margin;
                blocks = dx * dx + dy * dy + dz * dz <= radius * radius;
            }
            if (blocks) {
                add_violation(result, feature, "SPHERE", i,
                    "Collision sphere intersects the protected aperture footprint");
            }
        }

        for (std::size_t i = 0; i < collision_model.faces.size(); ++i) {
            const auto& face = collision_model.faces[i];
            if (face.a >= collision_model.vertices.size() ||
                face.b >= collision_model.vertices.size() ||
                face.c >= collision_model.vertices.size()) {
                add_violation(result, feature, "FACE", i,
                    "Collision face contains an out-of-range vertex index");
                continue;
            }
            const Vec3d& a = collision_model.vertices[face.a];
            const Vec3d& b = collision_model.vertices[face.b];
            const Vec3d& c = collision_model.vertices[face.c];
            if (!finite(a) || !finite(b) || !finite(c)) {
                add_violation(result, feature, "FACE", i,
                    "Collision face contains a non-finite vertex coordinate");
                continue;
            }

            bool blocks = false;
            if (has_polygon) {
                blocks = face_blocks_polygon(a, b, c, frame, opening, margin);
            } else if (feature.bounds.valid) {
                const Vec3d face_min{
                    std::min({a.x, b.x, c.x}),
                    std::min({a.y, b.y, c.y}),
                    std::min({a.z, b.z, c.z})
                };
                const Vec3d face_max{
                    std::max({a.x, b.x, c.x}),
                    std::max({a.y, b.y, c.y}),
                    std::max({a.z, b.z, c.z})
                };
                blocks =
                    face_max.x >= feature.bounds.min.x - margin &&
                    face_min.x <= feature.bounds.max.x + margin &&
                    face_max.y >= feature.bounds.min.y - margin &&
                    face_min.y <= feature.bounds.max.y + margin &&
                    face_max.z >= feature.bounds.min.z - margin &&
                    face_min.z <= feature.bounds.max.z + margin;
            }
            if (blocks) {
                add_violation(result, feature, "FACE", i,
                    "Collision triangle intersects the protected aperture plane and footprint");
            }
        }
    }

    add_fact(result.diagnostics.facts, "protected_region_count",
             std::to_string(protected_regions.size()));
    add_fact(result.diagnostics.facts, "negative_space_violation_count",
             std::to_string(result.violations.size()));

    result.passed = result.violations.empty();
    if (!result.passed) {
        result.diagnostics.status = ValidationStatus::Invalid;
        for (const auto& violation : result.violations) {
            add_error(result.diagnostics, "ERR_NEG_SPACE_BLOCKED",
                violation.reason + " (" + violation.feature_id + ", " +
                violation.blocking_primitive_type + ", index=" +
                std::to_string(violation.blocking_primitive_index) + ")",
                ErrorSeverity::Error,
                "Replace or split the blocking primitive so the protected aperture remains clear");
        }
    }
    return result;
}

}  // namespace colgen::spatial
