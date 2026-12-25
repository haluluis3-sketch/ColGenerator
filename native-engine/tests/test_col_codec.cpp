#include <cassert>
#include <cmath>
#include <cstdint>
#include "colgen/col_codec.hpp"
using namespace colgen;
namespace {
col::ColModel sample(ColTargetFormat f){col::ColModel m{};m.model_name="fixture";m.model_id=42;m.format=f;m.bounds_min={-1,-1,-1};m.bounds_max={2,2,2};m.bounds_center={0,0,0};m.bounds_radius=3;
m.vertices={{0,0,0},{1.5,0,0},{0,1.25,0.5}};m.faces={{0,1,2,{1,0,0,0}}};m.spheres.push_back({{0,0,0},0.5f,{2,0,0,0}});m.boxes.push_back({{-1,-1,-1},{1,1,1},{3,0,0,0}});return m;}
void roundtrip(ColTargetFormat f){auto m=sample(f);col::ColWriteConfig c{};c.target_format=f;auto w=col::write_col_model(m,c);assert(w.ok);auto r=col::read_col_buffer(w.bytes.data(),w.bytes.size());assert(r.ok);assert(r.model.vertices.size()==m.vertices.size());assert(r.model.faces.size()==1);assert(r.model.spheres.size()==1);assert(r.model.boxes.size()==1);assert(std::fabs(r.model.vertices[1].x-1.5)<1e-9);}
void quant(){auto q=col::evaluate_vertex_quantization({{0.001,0.002,0.003}},0.02);assert(q.within_range&&q.within_tolerance);assert(q.max_error_eq>0);auto bad=col::evaluate_vertex_quantization({{300,0,0}},0.02);assert(!bad.within_range&&bad.overflow_vertex_count==1);}
void rejects(){auto m=sample(ColTargetFormat::Col3);auto w=col::write_col_model(m);assert(w.ok);auto bad=w.bytes;bad[0]='X';assert(!col::read_col_buffer(bad.data(),bad.size()).ok);assert(!col::read_col_buffer(w.bytes.data(),w.bytes.size()-3).ok);auto idx=m;idx.faces[0].c=99;assert(!col::write_col_model(idx).ok);auto overflow=m;overflow.vertices[0].x=300;assert(!col::write_col_model(overflow).ok);}
void shadow_roundtrip(){auto m=sample(ColTargetFormat::Col3);m.shadow_vertices={{0,0,0},{0.5,0,0},{0,0.5,0}};m.shadow_faces={{0,1,2,{4,0,0,0}}};auto w=col::write_col_model(m);assert(w.ok);auto r=col::read_col_buffer(w.bytes.data(),w.bytes.size());assert(r.ok);assert(r.model.shadow_vertices.size()==3);assert(r.model.shadow_faces.size()==1);}
void bad_offset(){auto m=sample(ColTargetFormat::Col3);auto w=col::write_col_model(m);assert(w.ok);auto b=w.bytes;const std::uint32_t invalid=0xfffffffcu;for(int i=0;i<4;++i)b[104+i]=static_cast<std::uint8_t>((invalid>>(i*8))&255u);assert(!col::read_col_buffer(b.data(),b.size()).ok);}
void col4(){auto m=sample(ColTargetFormat::Col4Experimental);col::ColWriteConfig c{};c.target_format=ColTargetFormat::Col4Experimental;assert(!col::write_col_model(m,c).ok);c.allow_experimental_col4=true;auto w=col::write_col_model(m,c);assert(w.ok);assert(w.diagnostics.status==ValidationStatus::ValidWithWarnings);}
}
int main(){roundtrip(ColTargetFormat::Col2);roundtrip(ColTargetFormat::Col3);quant();rejects();shadow_roundtrip();bad_offset();col4();return 0;}
