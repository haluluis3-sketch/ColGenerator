#include "colgen/col_codec.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <type_traits>

namespace colgen::col {
namespace {
// GTA SA FileHeader stores char modelName[22] followed by uint16 modelId.
constexpr std::size_t kName=22, kBase=32, kBounds=40, kTable=72;
constexpr std::size_t kCol2TableBytes=36, kCol3TableBytes=48;
constexpr std::size_t kMaxRecords=1000000;
constexpr std::uint32_t kColFlagUsesDisks=1u;
constexpr std::uint32_t kColFlagNotEmpty=2u;
constexpr std::uint32_t kColFlagFaceGroups=8u;
constexpr std::uint32_t kColFlagShadowMesh=16u;
void error(DiagnosticLog& d,const char* id,const std::string& why,ErrorSeverity sev=ErrorSeverity::Error) {
 d.errors.push_back({id,"08. COL Serialization Engine",why,sev,"Reject malformed data; correct source geometry or binary layout."});
}
template<class T> void put(std::vector<std::uint8_t>& b,T v) {
 static_assert(std::is_integral_v<T>);
 using U=std::make_unsigned_t<T>; U x=static_cast<U>(v);
 for(std::size_t i=0;i<sizeof(T);++i) b.push_back(static_cast<std::uint8_t>((x>>(i*8))&0xffu));
}
void putf(std::vector<std::uint8_t>& b,float v) { std::uint32_t x; std::memcpy(&x,&v,4); put(b,x); }
void patch16(std::vector<std::uint8_t>& b,std::size_t p,std::uint16_t v) { for(int i=0;i<2;++i)b[p+i]=static_cast<std::uint8_t>((v>>(i*8))&255u); }
void patch32(std::vector<std::uint8_t>& b,std::size_t p,std::uint32_t v) { for(int i=0;i<4;++i)b[p+i]=static_cast<std::uint8_t>((v>>(i*8))&255u); }
template<class T> bool get(const std::uint8_t* b,std::size_t n,std::size_t p,T& v) {
 if(!b||p>n||n-p<sizeof(T))return false;
 using U=std::make_unsigned_t<T>; U x=0;
 for(std::size_t i=0;i<sizeof(T);++i)x|=static_cast<U>(b[p+i])<<(i*8);
 v=static_cast<T>(x); return true;
}
bool getf(const std::uint8_t* b,std::size_t n,std::size_t p,float& v) {
 std::uint32_t x=0;if(!get(b,n,p,x))return false;std::memcpy(&v,&x,4);return std::isfinite(v);
}
void putv3f(std::vector<std::uint8_t>& b,const Vec3f& v){putf(b,v.x);putf(b,v.y);putf(b,v.z);}
bool getv3f(const std::uint8_t* b,std::size_t n,std::size_t p,Vec3f& v){return getf(b,n,p,v.x)&&getf(b,n,p+4,v.y)&&getf(b,n,p+8,v.z);}
void putsurf(std::vector<std::uint8_t>& b,const ColSurface& s){b.push_back(s.material);b.push_back(s.flag);b.push_back(s.brightness);b.push_back(s.light);}
bool getsurf(const std::uint8_t* b,std::size_t n,std::size_t p,ColSurface& s){if(!b||p>n||n-p<4)return false;s={b[p],b[p+1],b[p+2],b[p+3]};return true;}
bool finite3(const Vec3f& v){return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z);}
bool encode(double v,std::int16_t& q) {
 if(!std::isfinite(v)||v<COL_VERTEX_QUANT_MIN||v>COL_VERTEX_QUANT_MAX)return false;
 const double r=std::round(v*COL_VERTEX_QUANT_SCALE);
 if(r<-32768.0||r>32767.0)return false;
 q=static_cast<std::int16_t>(r);return true;
}
double decode(std::int16_t q){return static_cast<double>(q)/COL_VERTEX_QUANT_SCALE;}
bool valid_bounds(const ColModel& m) {
 return finite3(m.bounds_min)&&finite3(m.bounds_max)&&finite3(m.bounds_center)&&std::isfinite(m.bounds_radius)&&m.bounds_radius>=0 &&
 m.bounds_min.x<=m.bounds_max.x&&m.bounds_min.y<=m.bounds_max.y&&m.bounds_min.z<=m.bounds_max.z;
}
bool inside_bounds(const Vec3d& v,const ColModel& m) {
 constexpr double eps=1e-4;
 if(v.x<m.bounds_min.x-eps||v.y<m.bounds_min.y-eps||v.z<m.bounds_min.z-eps||
    v.x>m.bounds_max.x+eps||v.y>m.bounds_max.y+eps||v.z>m.bounds_max.z+eps)return false;
 const double x=v.x-m.bounds_center.x,y=v.y-m.bounds_center.y,z=v.z-m.bounds_center.z;
 return x*x+y*y+z*z<=static_cast<double>(m.bounds_radius+eps)*(m.bounds_radius+eps);
}

bool surface_equal(const ColSurface& a,const ColSurface& b) {
 return a.material==b.material&&a.flag==b.flag&&
        a.brightness==b.brightness&&a.light==b.light;
}

bool sphere_inside_bounds(const ColSphere& sphere,const ColModel& model) {
 constexpr double eps=1e-4;
 const double radius=sphere.radius;
 if(sphere.center.x-radius<model.bounds_min.x-eps||
    sphere.center.y-radius<model.bounds_min.y-eps||
    sphere.center.z-radius<model.bounds_min.z-eps||
    sphere.center.x+radius>model.bounds_max.x+eps||
    sphere.center.y+radius>model.bounds_max.y+eps||
    sphere.center.z+radius>model.bounds_max.z+eps) return false;
 const double dx=static_cast<double>(sphere.center.x)-model.bounds_center.x;
 const double dy=static_cast<double>(sphere.center.y)-model.bounds_center.y;
 const double dz=static_cast<double>(sphere.center.z)-model.bounds_center.z;
 const double distance=std::sqrt(dx*dx+dy*dy+dz*dz);
 return distance+radius<=static_cast<double>(model.bounds_radius)+eps;
}

bool box_inside_bounds(const ColBox& box,const ColModel& model) {
 constexpr double eps=1e-4;
 if(box.min.x<model.bounds_min.x-eps||box.min.y<model.bounds_min.y-eps||
    box.min.z<model.bounds_min.z-eps||box.max.x>model.bounds_max.x+eps||
    box.max.y>model.bounds_max.y+eps||box.max.z>model.bounds_max.z+eps) return false;
 const double dx=std::max(std::fabs(static_cast<double>(box.min.x)-model.bounds_center.x),
                          std::fabs(static_cast<double>(box.max.x)-model.bounds_center.x));
 const double dy=std::max(std::fabs(static_cast<double>(box.min.y)-model.bounds_center.y),
                          std::fabs(static_cast<double>(box.max.y)-model.bounds_center.y));
 const double dz=std::max(std::fabs(static_cast<double>(box.min.z)-model.bounds_center.z),
                          std::fabs(static_cast<double>(box.max.z)-model.bounds_center.z));
 return dx*dx+dy*dy+dz*dz<=
        static_cast<double>(model.bounds_radius+eps)*(model.bounds_radius+eps);
}

bool serialized_model_matches(const ColModel& source,const ColModel& decoded,
                              double allowed_vertex_error) {
 std::string expected_name=source.model_name.substr(0, kName-1U);
 const std::size_t nul=expected_name.find('\\0');
 if(nul!=std::string::npos) expected_name.resize(nul);
 if(source.model_id!=decoded.model_id||source.format!=decoded.format||
    source.uses_disks!=decoded.uses_disks||expected_name!=decoded.model_name) return false;
 const auto same_vec3f=[](const Vec3f& a,const Vec3f& b) {
  return a.x==b.x&&a.y==b.y&&a.z==b.z;
 };
 if(!same_vec3f(source.bounds_min,decoded.bounds_min)||
    !same_vec3f(source.bounds_max,decoded.bounds_max)||
    !same_vec3f(source.bounds_center,decoded.bounds_center)||
    source.bounds_radius!=decoded.bounds_radius||
    source.spheres.size()!=decoded.spheres.size()||
    source.boxes.size()!=decoded.boxes.size()||
    source.vertices.size()!=decoded.vertices.size()||
    source.faces.size()!=decoded.faces.size()||
    source.shadow_vertices.size()!=decoded.shadow_vertices.size()||
    source.shadow_faces.size()!=decoded.shadow_faces.size()) return false;
 for(std::size_t i=0;i<source.spheres.size();++i) {
  const auto& a=source.spheres[i]; const auto& b=decoded.spheres[i];
  if(!same_vec3f(a.center,b.center)||a.radius!=b.radius||
     !surface_equal(a.surface,b.surface)) return false;
 }
 for(std::size_t i=0;i<source.boxes.size();++i) {
  const auto& a=source.boxes[i]; const auto& b=decoded.boxes[i];
  if(!same_vec3f(a.min,b.min)||!same_vec3f(a.max,b.max)||
     !surface_equal(a.surface,b.surface)) return false;
 }
 const auto vertices_match=[allowed_vertex_error](const auto& a,const auto& b) {
  for(std::size_t i=0;i<a.size();++i) {
   const double dx=a[i].x-b[i].x,dy=a[i].y-b[i].y,dz=a[i].z-b[i].z;
   if(std::sqrt(dx*dx+dy*dy+dz*dz)>allowed_vertex_error+1e-12) return false;
  }
  return true;
 };
 if(!vertices_match(source.vertices,decoded.vertices)||
    !vertices_match(source.shadow_vertices,decoded.shadow_vertices)) return false;
 const auto faces_match=[](const auto& a,const auto& b) {
  for(std::size_t i=0;i<a.size();++i) {
   if(a[i].a!=b[i].a||a[i].b!=b[i].b||a[i].c!=b[i].c||
      a[i].surface.material!=b[i].surface.material||
      a[i].surface.light!=b[i].surface.light) return false;
  }
  return true;
 };
 return faces_match(source.faces,decoded.faces)&&
        faces_match(source.shadow_faces,decoded.shadow_faces);
}
bool valid_indices(const std::vector<Vec3d>& v,const std::vector<ColFace>& f) {
 if(v.size()>65535||f.size()>kMaxRecords)return false;
 for(const auto& x:v)if(!std::isfinite(x.x)||!std::isfinite(x.y)||!std::isfinite(x.z))return false;
 for(const auto& x:f)if(x.a>=v.size()||x.b>=v.size()||x.c>=v.size())return false;
 return true;
}
std::uint32_t rel(std::size_t p){return static_cast<std::uint32_t>(p-4);}
bool section_ok(std::uint32_t off,std::uint32_t count,std::size_t stride,std::size_t end,std::size_t& abs) {
 if(count==0){abs=0;return off==0;}
 if(off<4||off%2!=0)return false;
 const std::uint64_t a=static_cast<std::uint64_t>(off)+4u, bytes=static_cast<std::uint64_t>(count)*stride;
 if(a>end||bytes>end-a)return false;
 abs=static_cast<std::size_t>(a);return true;
}
bool infer_packed_vertex_count(std::size_t begin,std::size_t end,std::size_t& count) {
 if(begin==0||end<begin)return false;
 const std::size_t span=end-begin;
 for(std::size_t padding=0;padding<=2;padding+=2) {
  if(span<padding||(span-padding)%6u!=0u)continue;
  const std::size_t candidate=(span-padding)/6u;
  if(candidate>65535u)continue;
  const std::size_t expected_padding=((candidate*6u)%4u)==0u?0u:2u;
  if(padding==expected_padding){count=candidate;return true;}
 }
 return false;
}
void put_faces(std::vector<std::uint8_t>& b,const std::vector<ColFace>& fs) {
 for(const auto& f:fs){put(b,f.a);put(b,f.b);put(b,f.c);b.push_back(f.surface.material);b.push_back(f.surface.light);}
}
bool read_faces(const std::uint8_t* d,std::size_t n,std::size_t p,std::uint32_t count,std::size_t nv,std::vector<ColFace>& out) {
 if(count>kMaxRecords||p>n||static_cast<std::uint64_t>(count)*8u>n-p)return false;
 out.reserve(count);
 for(std::uint32_t i=0;i<count;++i,p+=8){ColFace f{};if(!get(d,n,p,f.a)||!get(d,n,p+2,f.b)||!get(d,n,p+4,f.c))return false;
 f.surface.material=d[p+6];f.surface.light=d[p+7];if(f.a>=nv||f.b>=nv||f.c>=nv)return false;out.push_back(f);}
 return true;
}
} // namespace

QuantizationReport evaluate_vertex_quantization(const std::vector<Vec3d>& vs,double allowed) {
 QuantizationReport r{};r.within_range=true;r.allowed_error_eq=(std::isfinite(allowed)&&allowed>=0)?allowed:0.02;
 for(const auto& v:vs){std::int16_t x,y,z;if(!encode(v.x,x)||!encode(v.y,y)||!encode(v.z,z)){r.within_range=false;++r.overflow_vertex_count;continue;}
 const double dx=v.x-decode(x),dy=v.y-decode(y),dz=v.z-decode(z);r.max_error_eq=std::max(r.max_error_eq,std::sqrt(dx*dx+dy*dy+dz*dz));}
 r.within_tolerance=r.within_range&&r.max_error_eq<=r.allowed_error_eq;return r;
}

FaceQuantizationReport evaluate_face_quantization(
    const std::vector<Vec3d>& vertices, const std::vector<ColFace>& faces) {
 FaceQuantizationReport report{};
 report.topology_preserved=true;
 double minimum_area=std::numeric_limits<double>::infinity();
 constexpr double kDegenerateNormalLength=1e-10;
 constexpr double kRadiansToDegrees=57.2957795130823208768;
 const auto subtract=[](const Vec3d& a,const Vec3d& b) {
  return Vec3d{a.x-b.x,a.y-b.y,a.z-b.z};
 };
 const auto cross=[](const Vec3d& a,const Vec3d& b) {
  return Vec3d{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};
 };
 const auto dot=[](const Vec3d& a,const Vec3d& b) {
  return a.x*b.x+a.y*b.y+a.z*b.z;
 };
 const auto length=[](const Vec3d& v) {
  return std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);
 };
 for(std::size_t face_index=0;face_index<faces.size();++face_index) {
  const auto& face=faces[face_index];
  if(face.a>=vertices.size()||face.b>=vertices.size()||face.c>=vertices.size()) {
   if(report.invalid_face_count==0u) report.first_invalid_face_index=face_index;
   ++report.invalid_face_count;
   continue;
  }
  const Vec3d& a=vertices[face.a];
  const Vec3d& b=vertices[face.b];
  const Vec3d& c=vertices[face.c];
  std::int16_t ax=0,ay=0,az=0,bx=0,by=0,bz=0,cx=0,cy=0,cz=0;
  if(!encode(a.x,ax)||!encode(a.y,ay)||!encode(a.z,az)||
     !encode(b.x,bx)||!encode(b.y,by)||!encode(b.z,bz)||
     !encode(c.x,cx)||!encode(c.y,cy)||!encode(c.z,cz)) {
   if(report.invalid_face_count==0u) report.first_invalid_face_index=face_index;
   ++report.invalid_face_count;
   continue;
  }
  const Vec3d source_normal=cross(subtract(b,a),subtract(c,a));
  const Vec3d qa{decode(ax),decode(ay),decode(az)};
  const Vec3d qb{decode(bx),decode(by),decode(bz)};
  const Vec3d qc{decode(cx),decode(cy),decode(cz)};
  const Vec3d quantized_normal=cross(subtract(qb,qa),subtract(qc,qa));
  const double source_length=length(source_normal);
  const double quantized_length=length(quantized_normal);
  if(!std::isfinite(source_length)||source_length<=kDegenerateNormalLength) {
   if(report.source_degenerate_face_count==0u)
    report.first_source_degenerate_face_index=face_index;
   ++report.source_degenerate_face_count;
   continue;
  }
  if(!std::isfinite(quantized_length)||quantized_length<=kDegenerateNormalLength) {
   if(report.quantized_degenerate_face_count==0u)
    report.first_quantized_degenerate_face_index=face_index;
   ++report.quantized_degenerate_face_count;
   continue;
  }
  minimum_area=std::min(minimum_area,quantized_length*0.5);
  const double cosine=std::clamp(
      dot(source_normal,quantized_normal)/(source_length*quantized_length),-1.0,1.0);
  const double angle=std::acos(cosine)*kRadiansToDegrees;
  report.maximum_normal_deviation_degrees=
      std::max(report.maximum_normal_deviation_degrees,angle);
  // A 90-degree deviation is severe, but not a winding flip. Only an
  // opposite-facing quantized normal crosses the 90-degree boundary.
  if(cosine<0.0) {
   if(report.flipped_face_count==0u) report.first_flipped_face_index=face_index;
   ++report.flipped_face_count;
  }
 }
 report.minimum_quantized_area=std::isfinite(minimum_area)?minimum_area:0.0;
 report.topology_preserved=report.source_degenerate_face_count==0u&&
     report.quantized_degenerate_face_count==0u&&report.flipped_face_count==0u&&
     report.invalid_face_count==0u;
 return report;
}

static ColWriteResult write_col_model_impl(const ColModel& m,const ColWriteConfig& c) {
 ColWriteResult r{};r.diagnostics.level=ValidationLevel::L1_BinaryIntegrity;r.diagnostics.status=ValidationStatus::Invalid;
 const bool c4=c.target_format==ColTargetFormat::Col4Experimental;
 if(c4&&!c.allow_experimental_col4){error(r.diagnostics,"ERR_COL4_DISABLED","COL4 requires explicit experimental opt-in");r.diagnostics.status=ValidationStatus::Unsupported;return r;}
 if(c.target_format!=ColTargetFormat::Col2&&c.target_format!=ColTargetFormat::Col3&&!c4){error(r.diagnostics,"ERR_COL_FORMAT","Unsupported target format");return r;}
 if(!valid_bounds(m)||m.spheres.size()>kMaxRecords||m.boxes.size()>kMaxRecords||
    !valid_indices(m.vertices,m.faces)||!valid_indices(m.shadow_vertices,m.shadow_faces)){
  error(r.diagnostics,"ERR_COL_MODEL_INVALID","Invalid bounds, non-finite coordinates, primitive limit, or face index.");return r;
 }
 if(m.spheres.size()>std::numeric_limits<std::uint16_t>::max()||
    m.boxes.size()>std::numeric_limits<std::uint16_t>::max()||
    m.faces.size()>std::numeric_limits<std::uint16_t>::max()){
  error(r.diagnostics,"ERR_COL_PRIMITIVE_COUNT","COL sphere, box, and face counts are limited by their 16-bit header fields.");return r;
 }
 if(m.vertices.empty()!=m.faces.empty()){
  error(r.diagnostics,"ERR_COL_VERTEX_FACE_PAIR","The COL body has no standalone vertex count; main collision vertices and faces must either both be present or both be empty.");return r;
 }
 for(const auto& v:m.vertices)if(!inside_bounds(v,m)){error(r.diagnostics,"ERR_COL_BOUNDS_CONTAINMENT","A vertex lies outside the declared AABB or bounding sphere.");return r;}
 for(const auto& v:m.shadow_vertices)if(!inside_bounds(v,m)){error(r.diagnostics,"ERR_COL_SHADOW_BOUNDS","A shadow vertex lies outside the declared bounds.");return r;}
 for(const auto& s:m.spheres) {
  if(!finite3(s.center)||!std::isfinite(s.radius)||s.radius<0) {
   error(r.diagnostics,"ERR_COL_SPHERE_INVALID","Invalid sphere record.");return r;
  }
  if(!sphere_inside_bounds(s,m)) {
   error(r.diagnostics,"ERR_COL_SPHERE_BOUNDS","Sphere extent lies outside the declared model AABB or bounding sphere.");return r;
  }
 }
 for(const auto& b:m.boxes) {
  if(!finite3(b.min)||!finite3(b.max)||b.min.x>b.max.x||b.min.y>b.max.y||b.min.z>b.max.z) {
   error(r.diagnostics,"ERR_COL_BOX_INVALID","Invalid box record.");return r;
  }
  if(!box_inside_bounds(b,m)) {
   error(r.diagnostics,"ERR_COL_BOX_BOUNDS","Box extent lies outside the declared model AABB or bounding sphere.");return r;
  }
 }
 const auto unsupported_face_surface=[](const std::vector<ColFace>& faces) {
  return std::any_of(faces.begin(),faces.end(),[](const ColFace& face) {
   return face.surface.flag!=0U||face.surface.brightness!=0U;
  });
 };
 if(unsupported_face_surface(m.faces)||unsupported_face_surface(m.shadow_faces)) {
  error(r.diagnostics,"ERR_COL_FACE_SURFACE_FIELDS",
        "COL2/COL3 face records encode material and light only; non-zero face flag or brightness would be lost.");
  r.diagnostics.status=ValidationStatus::Unsupported;return r;
 }
 if(!std::isfinite(c.max_quantization_error_eq)||c.max_quantization_error_eq<0.0){
  error(r.diagnostics,"ERR_COL_QUANTIZATION_CONFIG",
        "Maximum quantization error must be finite and non-negative.");
  r.diagnostics.level=ValidationLevel::L4_NumericalAccuracy;
  return r;
 }
 r.quantization=evaluate_vertex_quantization(m.vertices,c.max_quantization_error_eq);
 if(!r.quantization.within_range||!r.quantization.within_tolerance){error(r.diagnostics,"ERR_COL_QUANTIZATION","Vertex quantization is out of range or exceeds E_q tolerance.");r.diagnostics.level=ValidationLevel::L4_NumericalAccuracy;return r;}
 r.face_quantization=evaluate_face_quantization(m.vertices,m.faces);
 if(!r.face_quantization.topology_preserved){
  error(r.diagnostics,"ERR_COL_FACE_QUANTIZATION",
      "Fixed-point COL quantization collapses, flips, or receives invalid source faces (source-degenerate="+
      std::to_string(r.face_quantization.source_degenerate_face_count)+
      ", quantized-degenerate="+std::to_string(r.face_quantization.quantized_degenerate_face_count)+
      ", flipped="+std::to_string(r.face_quantization.flipped_face_count)+
      ", invalid="+std::to_string(r.face_quantization.invalid_face_count)+
      ", first-source-degenerate="+
          std::to_string(r.face_quantization.first_source_degenerate_face_index)+
      ", first-quantized-degenerate="+
          std::to_string(r.face_quantization.first_quantized_degenerate_face_index)+
      ", first-flipped="+
          std::to_string(r.face_quantization.first_flipped_face_index)+
      ", first-invalid="+
          std::to_string(r.face_quantization.first_invalid_face_index)+
      ", max-normal-deviation-deg="+
          std::to_string(r.face_quantization.maximum_normal_deviation_degrees)+").");
  r.diagnostics.level=ValidationLevel::L4_NumericalAccuracy;return r;
 }
 if(c.target_format==ColTargetFormat::Col2&&(!m.shadow_vertices.empty()||!m.shadow_faces.empty())){error(r.diagnostics,"ERR_COL2_SHADOW","COL2 does not accept shadow mesh records.");return r;}
 if(m.shadow_vertices.empty()!=m.shadow_faces.empty()){error(r.diagnostics,"ERR_COL_SHADOW_EMPTY","Shadow vertices and shadow faces must either both be present or both be empty; the format table has no independent shadow-vertex count.");return r;}
 if(!m.shadow_vertices.empty()){
  const auto q=evaluate_vertex_quantization(m.shadow_vertices,c.max_quantization_error_eq);
  if(!q.within_range||!q.within_tolerance){error(r.diagnostics,"ERR_COL_SHADOW_QUANT","Shadow vertex quantization failed.");r.diagnostics.level=ValidationLevel::L4_NumericalAccuracy;return r;}
  r.shadow_face_quantization=evaluate_face_quantization(m.shadow_vertices,m.shadow_faces);
  if(!r.shadow_face_quantization.topology_preserved){
   error(r.diagnostics,"ERR_COL_SHADOW_FACE_QUANTIZATION",
       "Fixed-point COL shadow quantization collapses, flips, or receives invalid faces (quantized-degenerate="+
       std::to_string(r.shadow_face_quantization.quantized_degenerate_face_count)+
       ", flipped="+std::to_string(r.shadow_face_quantization.flipped_face_count)+
       ", invalid="+std::to_string(r.shadow_face_quantization.invalid_face_count)+
       ", first-quantized-degenerate="+
           std::to_string(r.shadow_face_quantization.first_quantized_degenerate_face_index)+
       ", first-flipped="+
           std::to_string(r.shadow_face_quantization.first_flipped_face_index)+
       ", first-invalid="+
           std::to_string(r.shadow_face_quantization.first_invalid_face_index)+").");
   r.diagnostics.level=ValidationLevel::L4_NumericalAccuracy;return r;
  }
 }
 const bool v3=c.target_format!=ColTargetFormat::Col2;
 const std::size_t table_bytes=v3?kCol3TableBytes:kCol2TableBytes;
 std::vector<std::uint8_t> b;b.reserve(120+m.spheres.size()*20+m.boxes.size()*28+m.vertices.size()*6+m.faces.size()*8);
 const char* magic=c.target_format==ColTargetFormat::Col2?"COL2":(c4?"COL4":"COL3");
 b.insert(b.end(),magic,magic+4);put<std::uint32_t>(b,0);
 char name[kName]{};const auto len=std::min(m.model_name.size(),kName-1);std::memcpy(name,m.model_name.data(),len);b.insert(b.end(),name,name+kName);
 put(b,m.model_id);
 putv3f(b,m.bounds_min);putv3f(b,m.bounds_max);putv3f(b,m.bounds_center);putf(b,m.bounds_radius);
 const std::size_t t=b.size();b.resize(t+table_bytes,0);
 const auto so=m.spheres.empty()?0u:rel(b.size());
 for(const auto& s:m.spheres){putv3f(b,s.center);putf(b,s.radius);putsurf(b,s.surface);}
 const auto bo=m.boxes.empty()?0u:rel(b.size());
 for(const auto& x:m.boxes){putv3f(b,x.min);putv3f(b,x.max);putsurf(b,x.surface);}
 const auto vo=m.vertices.empty()?0u:rel(b.size());
 for(const auto& v:m.vertices){std::int16_t x,y,z;encode(v.x,x);encode(v.y,y);encode(v.z,z);put(b,x);put(b,y);put(b,z);}
 while(b.size()%4)b.push_back(0);
 const auto fo=m.faces.empty()?0u:rel(b.size());put_faces(b,m.faces);
 std::uint32_t svo=0,sfo=0;
 if(v3&&!m.shadow_vertices.empty()){svo=rel(b.size());for(const auto& v:m.shadow_vertices){std::int16_t x,y,z;encode(v.x,x);encode(v.y,y);encode(v.z,z);put(b,x);put(b,y);put(b,z);}while(b.size()%4)b.push_back(0);sfo=m.shadow_faces.empty()?0u:rel(b.size());put_faces(b,m.shadow_faces);}
 if(b.size()>std::numeric_limits<std::uint32_t>::max()+std::size_t(8)){error(r.diagnostics,"ERR_COL_SIZE_LIMIT","COL buffer exceeds 32-bit size field.");return r;}
 patch32(b,4,static_cast<std::uint32_t>(b.size()-8));
 const std::uint32_t flags=(m.uses_disks?kColFlagUsesDisks:0u)|
     (m.spheres.empty()&&m.boxes.empty()&&m.faces.empty()?0u:kColFlagNotEmpty)|
     (m.shadow_faces.empty()?0u:kColFlagShadowMesh);
 patch16(b,t,static_cast<std::uint16_t>(m.spheres.size()));
 patch16(b,t+2,static_cast<std::uint16_t>(m.boxes.size()));
 patch16(b,t+4,static_cast<std::uint16_t>(m.faces.size()));
 b[t+6]=0u; // nLines (unsupported by this writer)
 b[t+7]=0u; // Native header alignment byte
 patch32(b,t+8,flags);
 patch32(b,t+12,so);patch32(b,t+16,bo);patch32(b,t+20,0u);
 patch32(b,t+24,vo);patch32(b,t+28,fo);patch32(b,t+32,0u);
 if(v3){patch32(b,t+36,static_cast<std::uint32_t>(m.shadow_faces.size()));patch32(b,t+40,svo);patch32(b,t+44,sfo);}
 if(c.run_readback_validation) {
  const auto rb=read_col_buffer(b.data(),b.size());
  if(!rb.ok||!serialized_model_matches(m,rb.model,r.quantization.allowed_error_eq)) {
   error(r.diagnostics,"ERR_COL_READBACK",
         "Serialized buffer did not reproduce model identity, bounds, primitive surfaces, topology, or quantized coordinates.",
         ErrorSeverity::Critical);
   return r;
  }
 }
 r.ok=true;r.bytes=std::move(b);r.diagnostics.status=c4?ValidationStatus::ValidWithWarnings:ValidationStatus::Valid;
 if(c4)error(r.diagnostics,"WARN_COL4_EXPERIMENTAL","COL4 is experimental and has not been verified against the target runtime.",ErrorSeverity::Warning);
 return r;
}

namespace {
ColWriteResult serialize_col2(const ColModel& model,const ColWriteConfig& config) {
 auto c=config;c.target_format=ColTargetFormat::Col2;c.allow_experimental_col4=false;
 return write_col_model_impl(model,c);
}
ColWriteResult serialize_col3(const ColModel& model,const ColWriteConfig& config) {
 auto c=config;c.target_format=ColTargetFormat::Col3;c.allow_experimental_col4=false;
 return write_col_model_impl(model,c);
}
ColWriteResult serialize_col4_experimental(const ColModel& model,const ColWriteConfig& config) {
 auto c=config;c.target_format=ColTargetFormat::Col4Experimental;
 return write_col_model_impl(model,c);
}
}
ColWriteResult write_col_model(const ColModel& model,const ColWriteConfig& config) {
 switch(config.target_format) {
  case ColTargetFormat::Col2:return serialize_col2(model,config);
  case ColTargetFormat::Col3:return serialize_col3(model,config);
  case ColTargetFormat::Col4Experimental:return serialize_col4_experimental(model,config);
 }
 ColWriteResult r{};r.diagnostics.level=ValidationLevel::L1_BinaryIntegrity;
 r.diagnostics.status=ValidationStatus::Unsupported;
 error(r.diagnostics,"ERR_COL_FORMAT","Unknown COL target format.");return r;
}

ColReadResult read_col_buffer(const std::uint8_t* d,std::size_t n) {
 ColReadResult r{};r.diagnostics.level=ValidationLevel::L1_BinaryIntegrity;r.diagnostics.status=ValidationStatus::Invalid;
 if(!d||n<kBase+kBounds+kCol2TableBytes){error(r.diagnostics,"ERR_COL_HEADER","Null or truncated COL header.");return r;}
 ColTargetFormat fmt;
 if(!std::memcmp(d,"COL2",4))fmt=ColTargetFormat::Col2;
 else if(!std::memcmp(d,"COL3",4))fmt=ColTargetFormat::Col3;
 else if(!std::memcmp(d,"COL4",4))fmt=ColTargetFormat::Col4Experimental;
 else{error(r.diagnostics,"ERR_COL_MAGIC","Invalid COL magic.");return r;}
 const bool v3=fmt!=ColTargetFormat::Col2;
 const std::size_t tb=v3?kCol3TableBytes:kCol2TableBytes,end_header=kTable+tb;
 std::uint32_t fs=0;
 if(!get(d,n,4,fs)||static_cast<std::uint64_t>(fs)+8u>n||
    static_cast<std::uint64_t>(fs)+8u<end_header){
  error(r.diagnostics,"ERR_COL_SIZE","Invalid COL declared file size.");return r;
 }
 const std::size_t end=static_cast<std::size_t>(fs)+8u;
 char name[kName+1]{};std::memcpy(name,d+8,kName);r.model.model_name=name;r.model.format=fmt;
 if(!get(d,n,30,r.model.model_id)||!getv3f(d,n,32,r.model.bounds_min)||
    !getv3f(d,n,44,r.model.bounds_max)||!getv3f(d,n,56,r.model.bounds_center)||
    !getf(d,n,68,r.model.bounds_radius)||!valid_bounds(r.model)){
  error(r.diagnostics,"ERR_COL_BOUNDS","Invalid or non-finite bounding volume.");return r;
 }

 // GTA SA stores uint16 sphere/box/face counts, uint8 line count, one alignment byte,
 // flags, and section offsets. Vertex count is not stored: infer it from section extents.
 std::uint16_t sc16=0,bc16=0,fc16=0;
 std::uint8_t line_count=0,header_alignment=0;
 std::uint32_t fc=0,flags=0,so=0,bo=0,lo=0,vo=0,fo=0,planes_offset=0;
 std::uint32_t sfc=0,svo=0,sfo=0;
 if(!get(d,n,72,sc16)||!get(d,n,74,bc16)||!get(d,n,76,fc16)||
    !get(d,n,78,line_count)||!get(d,n,79,header_alignment)||
    !get(d,n,80,flags)||!get(d,n,84,so)||!get(d,n,88,bo)||
    !get(d,n,92,lo)||!get(d,n,96,vo)||!get(d,n,100,fo)||
    !get(d,n,104,planes_offset)||
    (v3&&(!get(d,n,108,sfc)||!get(d,n,112,svo)||!get(d,n,116,sfo)))){
  error(r.diagnostics,"ERR_COL_TABLE","Truncated or invalid COL section table.");return r;
 }
 const std::uint32_t sc=sc16,bc=bc16;
 fc=fc16;
 r.model.uses_disks=(flags&kColFlagUsesDisks)!=0u;
 if(sc>kMaxRecords||bc>kMaxRecords||sfc>kMaxRecords){
  error(r.diagnostics,"ERR_COL_COUNT","Section count exceeds implementation limits.");return r;
 }
 if((flags&kColFlagFaceGroups)!=0u){
  error(r.diagnostics,"ERR_COL_FACE_GROUPS_UNSUPPORTED",
        "COL face groups are recognized but not decoded by this codec revision.");
  r.diagnostics.status=ValidationStatus::Unsupported;return r;
 }
 if((flags&~(kColFlagUsesDisks|kColFlagNotEmpty|kColFlagFaceGroups|kColFlagShadowMesh))!=0u){
  error(r.diagnostics,"ERR_COL_FLAGS","COL header contains unsupported flag bits.");return r;
 }
 if(header_alignment!=0u){
  error(r.diagnostics,"ERR_COL_HEADER_PADDING","COL header alignment byte must be zero.");return r;
 }
 if(line_count!=0u||lo!=0u){
  error(r.diagnostics,"ERR_COL_LINES_UNSUPPORTED","Non-empty line section is not supported by this milestone.");
  r.diagnostics.status=ValidationStatus::Unsupported;return r;
 }
 if(planes_offset!=0u){
  error(r.diagnostics,"ERR_COL_PLANES_UNSUPPORTED",
        "COL triangle-plane offset is non-zero but triangle-plane records are not supported by this codec revision.",
        ErrorSeverity::Warning);
  r.diagnostics.status=ValidationStatus::Unsupported;return r;
 }
 if(!v3&&(flags&kColFlagShadowMesh)!=0u){
  error(r.diagnostics,"ERR_COL2_SHADOW_FLAG","COL2 cannot carry the COL3 shadow-mesh flag.");return r;
 }
 const bool has_main_collision=sc!=0u||bc!=0u||fc!=0u;
 if(((flags&kColFlagNotEmpty)!=0u)!=has_main_collision){
  error(r.diagnostics,"ERR_COL_EMPTY_FLAG","COL not-empty flag does not agree with its sphere, box, and face counts.");return r;
 }
 if(((flags&kColFlagShadowMesh)!=0u)!=(sfc!=0u)){
  error(r.diagnostics,"ERR_COL_SHADOW_FLAG","COL3 shadow flag and shadow face count disagree.");return r;
 }

 std::size_t sp=0,bp=0,vp=0,fp=0,svp=0,sfp=0;
 if(!section_ok(so,sc,20,end,sp)||!section_ok(bo,bc,28,end,bp)||
    !section_ok(fo,fc,8,end,fp)||!section_ok(sfo,sfc,8,end,sfp)){
  error(r.diagnostics,"ERR_COL_OFFSET","Section offset, alignment, or extent is invalid.");return r;
 }
 std::size_t vc=0,svc=0;
 if(fc!=0u){
  if(!vo||!fo||!section_ok(vo,1u,6u,end,vp)||fp<=vp||
     !infer_packed_vertex_count(vp,fp,vc)||
     !section_ok(vo,static_cast<std::uint32_t>(vc),6u,end,vp)){
   error(r.diagnostics,"ERR_COL_VERTEX_EXTENT",
         "Vertex section extent cannot be inferred from the packed vertex array, alignment padding, and face offset.");return r;
  }
 }else if(vo||fo){
  error(r.diagnostics,"ERR_COL_VERTEX_WITHOUT_FACES",
        "COL has a vertex or face offset while the face count is zero.");return r;
 }
 if(sfc!=0u){
  if(!svo||!sfo||!section_ok(svo,1u,6u,end,svp)||sfp<=svp||
     !infer_packed_vertex_count(svp,sfp,svc)||
     !section_ok(svo,static_cast<std::uint32_t>(svc),6u,end,svp)){
   error(r.diagnostics,"ERR_COL_SHADOW_VERTEX_EXTENT",
         "Shadow vertex section extent cannot be inferred from its packed vertex array and face offset.");return r;
  }
 }else if(svo||sfo){
  error(r.diagnostics,"ERR_COL_SHADOW_OFFSET",
        "Shadow offsets exist without shadow faces.");return r;
 }
 if((so&&so%4u)||(bo&&bo%4u)||(vo&&vo%4u)||(fo&&fo%4u)||
    (svo&&svo%4u)||(sfo&&sfo%4u)){
  error(r.diagnostics,"ERR_COL_ALIGNMENT","A section offset violates 4-byte record alignment.");return r;
 }
 if(vc>65535u||svc>65535u){
  error(r.diagnostics,"ERR_COL_VERTEX_COUNT","Packed vertex count exceeds the 16-bit face-index capacity.");return r;
 }

 struct Range{std::size_t begin,end;};
 std::vector<Range> ranges;
 auto add_range=[&](std::uint32_t count,std::size_t begin,std::size_t stride){
  if(count)ranges.push_back({begin,begin+static_cast<std::size_t>(count)*stride});
 };
 add_range(sc,sp,20);add_range(bc,bp,28);
 if(vc)ranges.push_back({vp,fp}); // Includes the mandatory 0/2-byte vertex alignment pad.
 add_range(fc,fp,8);
 if(svc)ranges.push_back({svp,sfp}); // Includes shadow-vertex alignment padding.
 add_range(sfc,sfp,8);
 std::sort(ranges.begin(),ranges.end(),[](const Range& a,const Range& b){return a.begin<b.begin;});
 for(std::size_t i=0;i<ranges.size();++i){
  if(ranges[i].begin<end_header||(i&&ranges[i-1].end>ranges[i].begin)){
   error(r.diagnostics,"ERR_COL_SECTION_OVERLAP","COL sections overlap or point into the header.");return r;
  }
 }

 for(std::uint32_t i=0;i<sc;++i){
  ColSphere s{};
  if(!getv3f(d,end,sp+i*20,s.center)||!getf(d,end,sp+i*20+12,s.radius)||
     s.radius<0||!getsurf(d,end,sp+i*20+16,s.surface)){
   error(r.diagnostics,"ERR_COL_SPHERE","Invalid or truncated sphere section.");return r;
  }
  if(!sphere_inside_bounds(s,r.model)) {
   error(r.diagnostics,"ERR_COL_SPHERE_BOUNDS","Decoded sphere extent lies outside declared model bounds.");return r;
  }
  r.model.spheres.push_back(s);
 }
 for(std::uint32_t i=0;i<bc;++i){
  ColBox x{};
  if(!getv3f(d,end,bp+i*28,x.min)||!getv3f(d,end,bp+i*28+12,x.max)||
     !getsurf(d,end,bp+i*28+24,x.surface)||x.min.x>x.max.x||
     x.min.y>x.max.y||x.min.z>x.max.z){
   error(r.diagnostics,"ERR_COL_BOX","Invalid or truncated box section.");return r;
  }
  if(!box_inside_bounds(x,r.model)) {
   error(r.diagnostics,"ERR_COL_BOX_BOUNDS","Decoded box extent lies outside declared model bounds.");return r;
  }
  r.model.boxes.push_back(x);
 }
 for(std::size_t i=0;i<vc;++i){
  std::int16_t x=0,y=0,z=0;
  if(!get(d,end,vp+i*6,x)||!get(d,end,vp+i*6+2,y)||!get(d,end,vp+i*6+4,z)){
   error(r.diagnostics,"ERR_COL_VERTEX","Truncated vertex section.");return r;
  }
  r.model.vertices.push_back({decode(x),decode(y),decode(z)});
 }
 for(const auto& v:r.model.vertices){
  if(!inside_bounds(v,r.model)){
   error(r.diagnostics,"ERR_COL_BOUNDS_CONTAINMENT","Decoded vertex lies outside declared bounds.");return r;
  }
 }
 if(!read_faces(d,end,fp,fc,r.model.vertices.size(),r.model.faces)){
  error(r.diagnostics,"ERR_COL_FACE","Invalid face section or out-of-range vertex index.");return r;
 }
 for(std::size_t i=0;i<svc;++i){
  std::int16_t x=0,y=0,z=0;
  if(!get(d,end,svp+i*6,x)||!get(d,end,svp+i*6+2,y)||!get(d,end,svp+i*6+4,z)){
   error(r.diagnostics,"ERR_COL_SHADOW_VERTEX","Truncated shadow vertex section.");return r;
  }
  r.model.shadow_vertices.push_back({decode(x),decode(y),decode(z)});
 }
 for(const auto& v:r.model.shadow_vertices){
  if(!inside_bounds(v,r.model)){
   error(r.diagnostics,"ERR_COL_SHADOW_BOUNDS_CONTAINMENT","Decoded shadow vertex lies outside declared bounds.");return r;
  }
 }
 if(!read_faces(d,end,sfp,sfc,r.model.shadow_vertices.size(),r.model.shadow_faces)){
  error(r.diagnostics,"ERR_COL_SHADOW_FACE","Invalid shadow face section or out-of-range vertex index.");return r;
 }
 r.ok=true;r.diagnostics.status=fmt==ColTargetFormat::Col4Experimental?
     ValidationStatus::ValidWithWarnings:ValidationStatus::Valid;
 if(fmt==ColTargetFormat::Col4Experimental)
  error(r.diagnostics,"WARN_COL4_EXPERIMENTAL",
        "COL4 reader uses provisional COL3-compatible section layout; runtime compatibility is unverified.",
        ErrorSeverity::Warning);
 return r;
}
} // namespace colgen::col
