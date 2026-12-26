#include "colgen/geometry_reconstruction.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <tuple>
#include <vector>

namespace colgen::geom {
namespace {

struct EdgeKey {
    std::uint32_t a, b;
    bool operator<(const EdgeKey& rhs) const noexcept {
        return std::tie(a, b) < std::tie(rhs.a, rhs.b);
    }
};

struct EdgeUse {
    std::uint32_t count = 0;
    std::uint32_t first_triangle = 0;
    std::uint32_t first_from = 0;
    std::uint32_t first_to = 0;
    std::uint32_t second_triangle = 0;
    std::uint32_t second_from = 0;
    std::uint32_t second_to = 0;
};

struct QuantizedKey {
    std::int64_t x, y, z;
    bool operator<(const QuantizedKey& rhs) const noexcept {
        return std::tie(x, y, z) < std::tie(rhs.x, rhs.y, rhs.z);
    }
};

void add_error(DiagnosticLog& log, const char* id, const std::string& cause,
               ErrorSeverity severity, const char* recommendation) {
    log.errors.push_back(EngineError{id, "02. Geometry Reconstruction Engine",
                                     cause, severity, recommendation});
}

bool finite(const Vec3d& v) noexcept {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
Vec3d sub(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.x-b.x, a.y-b.y, a.z-b.z};
}
Vec3d cross(const Vec3d& a, const Vec3d& b) noexcept {
    return {a.y*b.z-a.z*b.y, a.z*b.x-a.x*b.z, a.x*b.y-a.y*b.x};
}
double dot(const Vec3d& a, const Vec3d& b) noexcept {
    return a.x*b.x+a.y*b.y+a.z*b.z;
}
double length(const Vec3d& v) noexcept { return std::sqrt(dot(v,v)); }
Vec3d normalized(const Vec3d& v) noexcept {
    const double n=length(v);
    return n > 0.0 && std::isfinite(n) ? Vec3d{v.x/n,v.y/n,v.z/n} : Vec3d{};
}
void expand_bounds(Aabb3d& b, const Vec3d& p) {
    if (!b.valid) { b.min=p; b.max=p; b.valid=true; return; }
    b.min={std::min(b.min.x,p.x),std::min(b.min.y,p.y),std::min(b.min.z,p.z)};
    b.max={std::max(b.max.x,p.x),std::max(b.max.y,p.y),std::max(b.max.z,p.z)};
}
std::int64_t quantize(double value, double epsilon) {
    const long double q=std::floor(static_cast<long double>(value)/epsilon);
    const long double lo=static_cast<long double>(std::numeric_limits<std::int64_t>::min()+2);
    const long double hi=static_cast<long double>(std::numeric_limits<std::int64_t>::max()-2);
    return static_cast<std::int64_t>(std::clamp(q,lo,hi));
}
bool near(const Vec3d& a,const Vec3d& b,double eps) {
    const Vec3d d=sub(a,b);
    return dot(d,d) <= eps*eps;
}
std::uint64_t fnv_byte(std::uint64_t h, std::uint8_t b) {
    return (h ^ b) * 1099511628211ULL;
}
template<class UInt>
std::uint64_t hash_unsigned(std::uint64_t h, UInt value) {
    std::uint64_t bits = static_cast<std::uint64_t>(value);
    for (std::size_t i=0;i<sizeof(UInt);++i) {
        h=fnv_byte(h,static_cast<std::uint8_t>(bits & 0xffu));
        bits >>= 8u;
    }
    return h;
}
std::uint64_t hash_string(std::uint64_t h,const std::string& s) {
    h=hash_unsigned(h,static_cast<std::uint64_t>(s.size()));
    for (unsigned char c:s) h=fnv_byte(h,c);
    return h;
}
std::uint64_t hash_double(std::uint64_t h,double v) {
    return hash_unsigned(h,std::bit_cast<std::uint64_t>(v));
}

} // namespace

std::string compute_canonical_fingerprint_hex(const CanonicalGeometry& g) {
    std::uint64_t h=14695981039346656037ULL;
    h=hash_string(h,g.model_name);
    h=hash_unsigned(h,static_cast<std::uint8_t>(g.geometry_kind));
    h=hash_unsigned(h,static_cast<std::uint8_t>(g.object_category));
    h=hash_unsigned(h,static_cast<std::uint8_t>(g.validation_status));
    h=hash_unsigned(h,static_cast<std::uint8_t>(g.validation_level));
    h=hash_unsigned(h,static_cast<std::uint64_t>(g.vertices.size()));
    for (const auto& v:g.vertices) { h=hash_double(h,v.x); h=hash_double(h,v.y); h=hash_double(h,v.z); }
    h=hash_unsigned(h,static_cast<std::uint64_t>(g.triangles.size()));
    for (std::size_t i=0;i<g.triangles.size();++i) {
        const auto& t=g.triangles[i];
        h=hash_unsigned(h,t.i0); h=hash_unsigned(h,t.i1); h=hash_unsigned(h,t.i2);
        h=hash_unsigned(h,i<g.triangle_material_indices.size()?g.triangle_material_indices[i]:0u);
        h=hash_unsigned(h,i<g.triangle_component_ids.size()?g.triangle_component_ids[i]:0u);
    }
    char out[17]{};
    std::snprintf(out,sizeof(out),"%016llx",static_cast<unsigned long long>(h));
    return out;
}

GeometryReconstructionResult reconstruct_geometry(const CanonicalGeometry& input,
                                                    const ReconstructionConfig& config) {
    GeometryReconstructionResult r{};
    r.geometry=input;
    r.geometry.geometric_facts.clear();
    r.geometry.functional_inferences.clear();
    r.diagnostics.level=ValidationLevel::L2_GeometricIntegrity;
    r.geometry.validation_level=ValidationLevel::L2_GeometricIntegrity;

    const double eps=(std::isfinite(config.duplicate_vertex_epsilon) && config.duplicate_vertex_epsilon>=0)
        ? config.duplicate_vertex_epsilon : 0.0;
    const double bucket_epsilon=std::max(eps,1e-12);
    const double area_eps=(std::isfinite(config.zero_area_epsilon) && config.zero_area_epsilon>=0)
        ? config.zero_area_epsilon : 1e-12;
    const double horizontal_min=std::clamp(config.horizontal_normal_z_min,-1.0,1.0);

    if (input.geometry_kind!=GeometryKind::StandardGeometry) {
        r.geometry.validation_status=ValidationStatus::Unsupported;
        r.diagnostics.status=ValidationStatus::Unsupported;
        add_error(r.diagnostics,"ERR_GEOM_UNSUPPORTED_KIND",
                  "Only standard static geometry is accepted by this reconstruction pass",
                  ErrorSeverity::Warning,"Preserve unsupported geometry without synthesizing a replacement mesh");
        return r;
    }
    if (input.vertices.empty() || input.triangles.empty()) {
        r.geometry.geometry_kind=GeometryKind::IncompleteGeometry;
        r.geometry.validation_status=ValidationStatus::Invalid;
        r.diagnostics.status=ValidationStatus::Invalid;
        add_error(r.diagnostics,"ERR_GEOM_EMPTY_MESH","Mesh has no vertices or no triangles",
                  ErrorSeverity::Error,"Provide indexed triangle geometry; no replacement is fabricated");
        return r;
    }
    if (input.vertices.size()>std::numeric_limits<std::uint32_t>::max()) {
        r.geometry.validation_status=ValidationStatus::Invalid;
        r.diagnostics.status=ValidationStatus::Invalid;
        add_error(r.diagnostics,"ERR_GEOM_VERTEX_LIMIT","Vertex count exceeds the 32-bit index contract",
                  ErrorSeverity::Critical,"Split or reject the mesh before reconstruction");
        return r;
    }

    if ((!input.triangle_material_indices.empty() &&
         input.triangle_material_indices.size() != input.triangles.size()) ||
        (!input.triangle_component_ids.empty() &&
         input.triangle_component_ids.size() != input.triangles.size())) {
        r.geometry.validation_status=ValidationStatus::Invalid;
        r.diagnostics.status=ValidationStatus::Invalid;
        add_error(r.diagnostics,"ERR_GEOM_FACE_ATTRIBUTE_LAYOUT",
                  "Per-triangle material or component metadata does not match the triangle count",
                  ErrorSeverity::Error,"Reject incomplete face metadata instead of filling missing values with Default");
        return r;
    }

    const bool has_vertex_normals=input.normals.size()==input.vertices.size();
    const bool has_vertex_colors=input.vertex_colors_rgba.size()==input.vertices.size()*4U;
    const bool has_valid_uv_layout=std::all_of(input.uv_sets.begin(),input.uv_sets.end(),
        [&](const std::vector<float>& set){return set.size()==input.vertices.size()*2U;});
    if ((!input.normals.empty() && !has_vertex_normals) ||
        (!input.vertex_colors_rgba.empty() && !has_vertex_colors) || !has_valid_uv_layout) {
        r.geometry.validation_status=ValidationStatus::Invalid;
        r.diagnostics.status=ValidationStatus::Invalid;
        add_error(r.diagnostics,"ERR_GEOM_ATTRIBUTE_LAYOUT",
                  "Vertex normals, UV sets, or prelight colors do not match the source vertex count",
                  ErrorSeverity::Error,"Reject malformed per-vertex attribute arrays before reconstruction");
        return r;
    }

    // A weld is permitted only when both vertices have the same incident
    // material/component signature and identical per-vertex seam attributes.
    // Per-face material data remains attached to each triangle after remapping.
    std::vector<std::vector<std::uint32_t>> material_signatures(input.vertices.size());
    std::vector<std::vector<std::uint32_t>> component_signatures(input.vertices.size());
    for (std::size_t ti=0;ti<input.triangles.size();++ti) {
        const auto& tri=input.triangles[ti];
        if (tri.i0>=input.vertices.size() || tri.i1>=input.vertices.size() || tri.i2>=input.vertices.size()) continue;
        const std::uint32_t material=ti<input.triangle_material_indices.size()
            ? input.triangle_material_indices[ti] : 0U;
        const std::uint32_t component=ti<input.triangle_component_ids.size()
            ? input.triangle_component_ids[ti] : 0U;
        for (const auto index:{tri.i0,tri.i1,tri.i2}) {
            material_signatures[index].push_back(material);
            component_signatures[index].push_back(component);
        }
    }
    for (std::size_t i=0;i<input.vertices.size();++i) {
        auto& materials=material_signatures[i];
        auto& components=component_signatures[i];
        std::sort(materials.begin(),materials.end());
        materials.erase(std::unique(materials.begin(),materials.end()),materials.end());
        std::sort(components.begin(),components.end());
        components.erase(std::unique(components.begin(),components.end()),components.end());
    }

    auto compatible_attributes=[&](std::size_t source,std::uint32_t candidate) {
        if (material_signatures[source]!=material_signatures[candidate] ||
            component_signatures[source]!=component_signatures[candidate]) return false;
        if (has_vertex_normals) {
            const auto& a=input.normals[source];
            const auto& b=input.normals[candidate];
            if (a.x!=b.x || a.y!=b.y || a.z!=b.z) return false;
        }
        for (const auto& set:input.uv_sets) {
            const std::size_t a=source*2U,b=static_cast<std::size_t>(candidate)*2U;
            if (set[a]!=set[b] || set[a+1U]!=set[b+1U]) return false;
        }
        if (has_vertex_colors) {
            const std::size_t a=source*4U,b=static_cast<std::size_t>(candidate)*4U;
            for (std::size_t channel=0;channel<4U;++channel)
                if (input.vertex_colors_rgba[a+channel]!=input.vertex_colors_rgba[b+channel]) return false;
        }
        return true;
    };

    std::vector<Vec3d> vertices;
    std::vector<Vec3d> clean_normals;
    std::vector<std::vector<float>> clean_uv_sets(input.uv_sets.size());
    std::vector<std::uint8_t> clean_vertex_colors;
    std::vector<std::uint32_t> remap(input.vertices.size());
    std::map<QuantizedKey,std::vector<std::uint32_t>> buckets;
    Aabb3d bounds{};
    for (std::size_t i=0;i<input.vertices.size();++i) {
        const auto& v=input.vertices[i];
        if (!finite(v)) {
            r.geometry.validation_status=ValidationStatus::Invalid;
            r.diagnostics.status=ValidationStatus::Invalid;
            add_error(r.diagnostics,"ERR_GEOM_NONFINITE_VERTEX","Non-finite vertex coordinate found",
                      ErrorSeverity::Error,"Reject or sanitize non-finite coordinates at the source boundary");
            return r;
        }
        const QuantizedKey key{quantize(v.x,bucket_epsilon),quantize(v.y,bucket_epsilon),quantize(v.z,bucket_epsilon)};
        bool found=false;
        bool seam_candidate=false;
        for (int dx=-1;dx<=1 && !found;++dx)
            for (int dy=-1;dy<=1 && !found;++dy)
                for (int dz=-1;dz<=1 && !found;++dz) {
                    const QuantizedKey probe{key.x+dx,key.y+dy,key.z+dz};
                    const auto it=buckets.find(probe);
                    if (it==buckets.end()) continue;
                    for (auto candidate:it->second) {
                        if (!near(v,vertices[candidate],eps)) continue;
                        if (!compatible_attributes(i,candidate)) { seam_candidate=true; continue; }
                        remap[i]=candidate; found=true; ++r.duplicate_vertex_count; break;
                    }
                }
        if (!found) {
            const auto index=static_cast<std::uint32_t>(vertices.size());
            vertices.push_back(v); remap[i]=index; buckets[key].push_back(index);
            if (has_vertex_normals) clean_normals.push_back(input.normals[i]);
            for (std::size_t set_index=0;set_index<input.uv_sets.size();++set_index) {
                const auto& source_set=input.uv_sets[set_index];
                clean_uv_sets[set_index].push_back(source_set[i*2U]);
                clean_uv_sets[set_index].push_back(source_set[i*2U+1U]);
            }
            if (has_vertex_colors) {
                const std::size_t color_offset=i*4U;
                for (std::size_t channel=0;channel<4U;++channel)
                    clean_vertex_colors.push_back(input.vertex_colors_rgba[color_offset+channel]);
            }
            expand_bounds(bounds,v);
        }
        if (seam_candidate && !found) ++r.seam_protected_vertex_count;
    }

    struct Tri { TriangleIndices indices; std::uint32_t material,component,source; Vec3d normal; double area; };
    std::vector<Tri> valid;
    valid.reserve(input.triangles.size());
    double total_area=0.0, upward_area=0.0;
    for (std::size_t i=0;i<input.triangles.size();++i) {
        const auto& raw=input.triangles[i];
        if (raw.i0>=remap.size() || raw.i1>=remap.size() || raw.i2>=remap.size()) {
            ++r.invalid_index_triangle_count; continue;
        }
        const auto a=remap[raw.i0], b=remap[raw.i1], c=remap[raw.i2];
        if (a==b || b==c || c==a) { ++r.degenerate_triangle_count; continue; }
        const Vec3d cr=cross(sub(vertices[b],vertices[a]),sub(vertices[c],vertices[a]));
        const double twice_area=length(cr);
        const double area=0.5*twice_area;
        if (!std::isfinite(area) || area<=area_eps) { ++r.zero_area_triangle_count; continue; }
        const Vec3d n=normalized(cr);
        valid.push_back({{a,b,c},
            i<input.triangle_material_indices.size()?input.triangle_material_indices[i]:0u,
            i<input.triangle_component_ids.size()?input.triangle_component_ids[i]:0u,
            static_cast<std::uint32_t>(i),n,area});
        total_area+=area;
        if (n.z>=horizontal_min) upward_area+=area;
    }
    if (config.sort_canonical) {
        std::stable_sort(valid.begin(),valid.end(),[](const Tri& a,const Tri& b) {
            return std::tie(a.component,a.indices.i0,a.indices.i1,a.indices.i2,a.material,a.source) <
                   std::tie(b.component,b.indices.i0,b.indices.i1,b.indices.i2,b.material,b.source);
        });
    }

    std::vector<std::uint32_t> parent(vertices.size());
    std::iota(parent.begin(),parent.end(),0u);
    auto root=[&](std::uint32_t x) {
        while (parent[x]!=x) { parent[x]=parent[parent[x]]; x=parent[x]; }
        return x;
    };
    auto unite=[&](std::uint32_t a,std::uint32_t b) {
        a=root(a); b=root(b); if (a!=b) parent[b]=a;
    };
    std::map<EdgeKey,EdgeUse> edges;
    std::uint32_t coplanar_adjacent_pairs=0;
    const double planar_threshold=std::clamp(config.planar_normal_dot_threshold,-1.0,1.0);
    std::vector<TriangleIndices> triangles;
    std::vector<std::uint32_t> materials,components;
    triangles.reserve(valid.size()); materials.reserve(valid.size()); components.reserve(valid.size());
    for (std::size_t ti=0;ti<valid.size();++ti) {
        const auto& t=valid[ti];
        triangles.push_back(t.indices); materials.push_back(t.material); components.push_back(t.component);
        unite(t.indices.i0,t.indices.i1); unite(t.indices.i1,t.indices.i2); unite(t.indices.i2,t.indices.i0);
        const std::uint32_t from[3]={t.indices.i0,t.indices.i1,t.indices.i2};
        const std::uint32_t to[3]={t.indices.i1,t.indices.i2,t.indices.i0};
        for (int e=0;e<3;++e) {
            const EdgeKey key{std::min(from[e],to[e]),std::max(from[e],to[e])};
            auto& use=edges[key];
            if (use.count==0) { use.first_triangle=static_cast<std::uint32_t>(ti); use.first_from=from[e]; use.first_to=to[e]; }
            else if (use.count==1) { use.second_triangle=static_cast<std::uint32_t>(ti); use.second_from=from[e]; use.second_to=to[e]; }
            ++use.count;
        }
        if (has_vertex_normals) {
            const auto& raw=input.triangles[t.source];
            const Vec3d n0=normalized(input.normals[raw.i0]);
            const Vec3d n1=normalized(input.normals[raw.i1]);
            const Vec3d n2=normalized(input.normals[raw.i2]);
            const Vec3d avg=normalized({n0.x+n1.x+n2.x,n0.y+n1.y+n2.y,n0.z+n1.z+n2.z});
            const double nd=dot(avg,t.normal);
            if (length(avg)>0.5 && nd < -0.5) {
                ++r.inverted_normal_triangle_count;
                r.orientation_issues.push_back({static_cast<std::uint32_t>(ti),0,0,nd,
                    "Face normal opposes supplied vertex normals"});
            }
        }
    }
    for (const auto& entry:edges) {
        const auto& key=entry.first; const auto& use=entry.second;
        if (use.count==1) ++r.boundary_edge_count;
        else if (use.count>2) ++r.non_manifold_edge_count;
        else if (use.count==2) {
            const double normal_dot=dot(valid[use.first_triangle].normal,valid[use.second_triangle].normal);
            if (normal_dot>=planar_threshold) ++coplanar_adjacent_pairs;
            if (use.first_from==use.second_from && use.first_to==use.second_to) {
                r.orientation_issues.push_back({use.second_triangle,key.a,key.b,normal_dot,
                    "Adjacent faces traverse their shared edge in the same direction"});
            }
        }
    }

    std::vector<std::uint32_t> roots;
    std::vector<bool> referenced(vertices.size(),false);
    for (const auto& t:triangles) { referenced[t.i0]=true; referenced[t.i1]=true; referenced[t.i2]=true; }
    for (std::uint32_t i=0;i<referenced.size();++i) if (referenced[i]) roots.push_back(root(i));
    std::sort(roots.begin(),roots.end()); roots.erase(std::unique(roots.begin(),roots.end()),roots.end());

    r.valid_triangle_count=static_cast<std::uint32_t>(triangles.size());
    r.geometry.vertices=std::move(vertices);
    r.geometry.triangles=std::move(triangles);
    r.geometry.triangle_material_indices=std::move(materials);
    r.geometry.triangle_component_ids=std::move(components);
    if (has_vertex_normals) r.geometry.normals=std::move(clean_normals); else r.geometry.normals.clear();
    r.geometry.uv_sets=std::move(clean_uv_sets);
    if (has_vertex_colors) r.geometry.vertex_colors_rgba=std::move(clean_vertex_colors);
    r.geometry.bounds_aabb=bounds;
    if (bounds.valid) {
        const Vec3d center{(bounds.min.x+bounds.max.x)*0.5,(bounds.min.y+bounds.max.y)*0.5,(bounds.min.z+bounds.max.z)*0.5};
        double radius2=0.0;
        for (const auto& v:r.geometry.vertices) { const auto d=sub(v,center); radius2=std::max(radius2,dot(d,d)); }
        r.geometry.bounds_sphere={center,std::sqrt(radius2),true};
    }
    r.geometry.topology.has_degenerate_triangles=(r.degenerate_triangle_count>0 || r.zero_area_triangle_count>0);
    r.geometry.topology.has_invalid_indices=r.invalid_index_triangle_count>0;
    r.geometry.topology.has_duplicate_vertices=r.duplicate_vertex_count>0;
    r.geometry.topology.has_open_boundaries=r.boundary_edge_count>0;
    r.geometry.topology.has_non_manifold_edges=r.non_manifold_edge_count>0;
    r.geometry.topology.connected_component_count=static_cast<std::uint32_t>(roots.size());

    auto fact=[&](const char* id,std::size_t value) {
        r.geometry.geometric_facts.push_back({id,std::to_string(value)});
    };
    fact("clean_vertex_count",r.geometry.vertices.size());
    fact("welded_duplicate_vertex_count",r.duplicate_vertex_count);
    fact("seam_protected_vertex_count",r.seam_protected_vertex_count);
    fact("valid_triangle_count",r.valid_triangle_count);
    fact("connected_component_count",roots.size());
    fact("boundary_edge_count",r.boundary_edge_count);
    fact("non_manifold_edge_count",r.non_manifold_edge_count);
    r.geometry.geometric_facts.push_back({"total_surface_area",std::to_string(total_area)});
    fact("coplanar_adjacent_face_pairs",coplanar_adjacent_pairs);
    if (total_area>0.0 && upward_area/total_area>=0.5) {
        r.geometry.geometric_facts.push_back({"dominant_horizontal_upward_surface","true"});
        r.geometry.functional_inferences.push_back({"candidate_walkable_or_floor_surface",0.60,
            "At least half of measured triangle area faces upward; semantic role remains unverified"});
    }
    if (r.boundary_edge_count>0)
        r.geometry.functional_inferences.push_back({"potential_opening_or_open_shell",0.50,
            "Boundary edges exist; this does not establish whether an opening is intentional"});

    if (r.invalid_index_triangle_count) add_error(r.diagnostics,"ERR_GEOM_INVALID_INDICES",
        "Triangles with out-of-range indices were excluded",ErrorSeverity::Error,"Check source index buffers");
    if (r.degenerate_triangle_count || r.zero_area_triangle_count) add_error(r.diagnostics,"WARN_GEOM_DEGENERATE_TRIS",
        "Repeated-index or zero-area triangles were excluded",ErrorSeverity::Warning,"Inspect source precision and face topology");
    if (r.boundary_edge_count) add_error(r.diagnostics,"WARN_GEOM_OPEN_BOUNDARY",
        "Open boundary edges detected; they were not sealed",ErrorSeverity::Warning,"Preserve and inspect structural openings");
    if (r.non_manifold_edge_count) add_error(r.diagnostics,"WARN_GEOM_NON_MANIFOLD",
        "Edges with more than two incident faces detected",ErrorSeverity::Warning,"Inspect non-manifold topology without deleting components");
    if (!r.orientation_issues.empty()) add_error(r.diagnostics,"WARN_GEOM_ORIENTATION",
        "Potential face winding or supplied-normal orientation conflicts detected",ErrorSeverity::Warning,"Review orientation before downstream serialization");

    r.reconstructed_ok=(r.invalid_index_triangle_count==0 && r.valid_triangle_count>0);
    const bool warning=!r.diagnostics.errors.empty();
    const auto status=!r.reconstructed_ok?ValidationStatus::Invalid:
        (warning?ValidationStatus::ValidWithWarnings:ValidationStatus::Valid);
    r.geometry.validation_status=status;
    r.diagnostics.status=status;
    r.diagnostics.facts=r.geometry.geometric_facts;
    r.diagnostics.inferences=r.geometry.functional_inferences;
    return r;
}

} // namespace colgen::geom
