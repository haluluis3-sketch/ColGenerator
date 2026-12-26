#include <cassert>
#include <cmath>
#include <cstdint>
#include <limits>
#include "colgen/col_codec.hpp"

using namespace colgen;

namespace {
std::uint16_t u16(const std::vector<std::uint8_t>& b,std::size_t p) {
    assert(p+2<=b.size());
    return static_cast<std::uint16_t>(b[p]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(b[p+1])<<8u);
}
std::uint32_t u32(const std::vector<std::uint8_t>& b,std::size_t p) {
    assert(p+4<=b.size());
    return static_cast<std::uint32_t>(b[p]) |
        (static_cast<std::uint32_t>(b[p+1])<<8u) |
        (static_cast<std::uint32_t>(b[p+2])<<16u) |
        (static_cast<std::uint32_t>(b[p+3])<<24u);
}
void put32(std::vector<std::uint8_t>& b,std::size_t p,std::uint32_t v) {
    assert(p+4<=b.size());
    for(std::size_t i=0;i<4;++i)
        b[p+i]=static_cast<std::uint8_t>((v>>(i*8u))&0xffu);
}

col::ColModel sample(ColTargetFormat f) {
    col::ColModel m{};
    m.model_name="fixture";
    m.model_id=42;
    m.format=f;
    m.bounds_min={-1,-1,-1};
    m.bounds_max={2,2,2};
    m.bounds_center={0,0,0};
    m.bounds_radius=3;
    m.vertices={{0,0,0},{1.5,0,0},{0,1.25,0.5}};
    m.faces={{0,1,2,{1,0,0,0}}};
    m.spheres.push_back({{0,0,0},0.5f,{2,0,0,0}});
    m.boxes.push_back({{-1,-1,-1},{1,1,1},{3,0,0,0}});
    return m;
}

void roundtrip(ColTargetFormat f) {
    auto m=sample(f);
    col::ColWriteConfig c{};
    c.target_format=f;
    auto w=col::write_col_model(m,c);
    assert(w.ok);
    auto r=col::read_col_buffer(w.bytes.data(),w.bytes.size());
    assert(r.ok);
    assert(r.model.model_name==m.model_name);
    assert(r.model.model_id==m.model_id);
    assert(r.model.vertices.size()==m.vertices.size());
    assert(r.model.faces.size()==1);
    assert(r.model.spheres.size()==1);
    assert(r.model.boxes.size()==1);
    assert(std::fabs(r.model.vertices[1].x-1.5)<1e-9);
}

void header_layout(ColTargetFormat f) {
    auto m=sample(f);
    col::ColWriteConfig c{};
    c.target_format=f;
    auto w=col::write_col_model(m,c);
    assert(w.ok);

    // GTA COL2/COL3 header: uint16 sphere/box/face counts, uint8 line count,
    // alignment byte, flags, then section offsets. There is no vertex-count field.
    // FileHeader stores 22 name bytes followed by the uint16 model ID.
    assert(u16(w.bytes,30)==42);
    assert(std::string(reinterpret_cast<const char*>(w.bytes.data()+8))=="fixture");
    assert(u16(w.bytes,72)==1);
    assert(u16(w.bytes,74)==1);
    assert(u16(w.bytes,76)==1);
    assert(w.bytes[78]==0);      // nLines
    assert(w.bytes[79]==0);      // header alignment byte
    assert(u32(w.bytes,80)==2); // non-empty; face groups and shadow mesh absent
    assert(u32(w.bytes,84)!=0);  // sphere offset
    assert(u32(w.bytes,88)!=0);  // box offset
    assert(u32(w.bytes,92)==0);  // line offset
    assert(u32(w.bytes,96)!=0);  // vertex offset
    assert(u32(w.bytes,100)!=0); // face offset
    assert(u32(w.bytes,104)==0); // triangle-plane offset
    if(f!=ColTargetFormat::Col2) {
        assert(u32(w.bytes,108)==0);
        assert(u32(w.bytes,112)==0);
        assert(u32(w.bytes,116)==0);
    }
    auto r=col::read_col_buffer(w.bytes.data(),w.bytes.size());
    assert(r.ok && r.model.vertices.size()==3);
}

void quant() {
    auto q=col::evaluate_vertex_quantization({{0.001,0.002,0.003}},0.02);
    assert(q.within_range&&q.within_tolerance);
    assert(q.max_error_eq>0);
    auto bad=col::evaluate_vertex_quantization({{300,0,0}},0.02);
    assert(!bad.within_range&&bad.overflow_vertex_count==1);
}

void rejects_invalid_quantization_config() {
    auto model = sample(ColTargetFormat::Col3);
    col::ColWriteConfig config{};
    config.max_quantization_error_eq = -0.001;
    auto negative = col::write_col_model(model, config);
    assert(!negative.ok);
    assert(!negative.diagnostics.errors.empty());
    assert(negative.diagnostics.errors.back().error_id == "ERR_COL_QUANTIZATION_CONFIG");

    config.max_quantization_error_eq = std::numeric_limits<double>::quiet_NaN();
    auto non_finite = col::write_col_model(model, config);
    assert(!non_finite.ok);
    assert(!non_finite.diagnostics.errors.empty());
    assert(non_finite.diagnostics.errors.back().error_id == "ERR_COL_QUANTIZATION_CONFIG");
}

void rejects_quantization_collapsed_faces() {
    auto m=sample(ColTargetFormat::Col3);
    m.bounds_min={-1,-1,-1};
    m.bounds_max={1,1,1};
    m.bounds_center={0,0,0};
    m.bounds_radius=2;
    m.vertices={
        {-0.5,-0.5,0},{0.5,-0.5,0},{0,0.5,0},
        {0,0,0},{0.001,0,0},{0,0.001,0}
    };
    m.faces={{0,1,2,{1,0,0,0}},{3,4,5,{1,0,0,0}}};

    const auto face_report=col::evaluate_face_quantization(m.vertices,m.faces);
    assert(!face_report.topology_preserved);
    assert(face_report.source_degenerate_face_count==0);
    assert(face_report.quantized_degenerate_face_count==1);
    assert(face_report.first_quantized_degenerate_face_index==1U);
    assert(face_report.flipped_face_count==0);

    const auto write=col::write_col_model(m);
    assert(!write.ok);
    assert(!write.diagnostics.errors.empty());
    assert(write.diagnostics.errors.back().error_id=="ERR_COL_FACE_QUANTIZATION");
    assert(write.diagnostics.errors.back().technical_cause.find(
        "first-quantized-degenerate=1")!=std::string::npos);
}

void rejects_collapsed_shadow_faces() {
    auto m=sample(ColTargetFormat::Col3);
    m.shadow_vertices={{0,0,0},{0.001,0,0},{0,0.001,0}};
    m.shadow_faces={{0,1,2,{4,0,0,0}}};
    const auto report=col::evaluate_face_quantization(m.shadow_vertices,m.shadow_faces);
    assert(!report.topology_preserved);
    assert(report.quantized_degenerate_face_count==1);
    assert(report.first_quantized_degenerate_face_index==0U);
    const auto write=col::write_col_model(m);
    assert(!write.ok);
    assert(!write.diagnostics.errors.empty());
    assert(write.diagnostics.errors.back().error_id=="ERR_COL_SHADOW_FACE_QUANTIZATION");
}

void rejects() {
    auto m=sample(ColTargetFormat::Col3);
    auto w=col::write_col_model(m);
    assert(w.ok);
    auto bad=w.bytes;
    bad[0]='X';
    assert(!col::read_col_buffer(bad.data(),bad.size()).ok);
    assert(!col::read_col_buffer(w.bytes.data(),w.bytes.size()-3).ok);
    auto idx=m;
    idx.faces[0].c=99;
    assert(!col::write_col_model(idx).ok);
    auto overflow=m;
    overflow.vertices[0].x=300;
    assert(!col::write_col_model(overflow).ok);
}

void rejects_legacy_mispacked_header() {
    auto m=sample(ColTargetFormat::Col3);
    auto w=col::write_col_model(m);
    assert(w.ok);
    auto legacy=w.bytes;
    // Recreate the previous writer's four-u32 count table. A conforming
    // COL2/COL3 reader must reject it rather than accepting its mirrored layout.
    put32(legacy,72,1); // old sphere count
    put32(legacy,76,1); // old box count -> invalid face count interpretation
    put32(legacy,80,1); // old face count -> invalid flags
    put32(legacy,84,3); // old vertex count -> invalid sphere offset
    assert(!col::read_col_buffer(legacy.data(),legacy.size()).ok);
}

void legacy_uses_disks_flag_roundtrip() {
    auto model = sample(ColTargetFormat::Col3);
    model.uses_disks = true;
    const auto write = col::write_col_model(model);
    assert(write.ok);
    assert((u32(write.bytes,80) & 1U) != 0U);
    const auto read = col::read_col_buffer(write.bytes.data(),write.bytes.size());
    assert(read.ok && read.model.uses_disks);
}

void shadow_roundtrip() {
    auto m=sample(ColTargetFormat::Col3);
    m.shadow_vertices={{0,0,0},{0.5,0,0},{0,0.5,0}};
    m.shadow_faces={{0,1,2,{4,0,0,0}}};
    auto w=col::write_col_model(m);
    assert(w.ok);
    assert(u32(w.bytes,80)==18); // non-empty + shadow mesh
    assert(u32(w.bytes,108)==1);
    assert(u32(w.bytes,112)!=0);
    assert(u32(w.bytes,116)!=0);
    auto r=col::read_col_buffer(w.bytes.data(),w.bytes.size());
    assert(r.ok);
    assert(r.model.shadow_vertices.size()==3);
    assert(r.model.shadow_faces.size()==1);
}

void bad_offset() {
    auto m=sample(ColTargetFormat::Col3);
    auto w=col::write_col_model(m);
    assert(w.ok);
    auto b=w.bytes;
    put32(b,100,0xfffffffcu); // face offset
    assert(!col::read_col_buffer(b.data(),b.size()).ok);
}

void count_limits() {
    auto m=sample(ColTargetFormat::Col3);
    m.spheres.resize(static_cast<std::size_t>(std::numeric_limits<std::uint16_t>::max())+1u);
    auto w=col::write_col_model(m);
    assert(!w.ok);

    auto face_overflow=sample(ColTargetFormat::Col3);
    face_overflow.faces.resize(static_cast<std::size_t>(std::numeric_limits<std::uint16_t>::max())+1u);
    auto face_write=col::write_col_model(face_overflow);
    assert(!face_write.ok);
}

void rejects_unsupported_lines_and_planes() {
    auto m=sample(ColTargetFormat::Col3);
    auto w=col::write_col_model(m);
    assert(w.ok);
    auto line_file=w.bytes;
    line_file[78]=1u; // nLines is a uint8 field in the GTA header
    auto line_read=col::read_col_buffer(line_file.data(),line_file.size());
    assert(!line_read.ok && line_read.diagnostics.status==ValidationStatus::Unsupported);

    auto plane_file=w.bytes;
    put32(plane_file,104,4u); // offPlanes is present, but plane decoding is not implemented
    auto plane_read=col::read_col_buffer(plane_file.data(),plane_file.size());
    assert(!plane_read.ok && plane_read.diagnostics.status==ValidationStatus::Unsupported);
}

void col4() {
    auto m=sample(ColTargetFormat::Col4Experimental);
    col::ColWriteConfig c{};
    c.target_format=ColTargetFormat::Col4Experimental;
    assert(!col::write_col_model(m,c).ok);
    c.allow_experimental_col4=true;
    auto w=col::write_col_model(m,c);
    assert(w.ok);
    assert(w.diagnostics.status==ValidationStatus::ValidWithWarnings);
}
}

int main() {
    roundtrip(ColTargetFormat::Col2);
    roundtrip(ColTargetFormat::Col3);
    header_layout(ColTargetFormat::Col2);
    header_layout(ColTargetFormat::Col3);
    quant();
    rejects_invalid_quantization_config();
    rejects_quantization_collapsed_faces();
    rejects_collapsed_shadow_faces();
    rejects();
    rejects_legacy_mispacked_header();
    legacy_uses_disks_flag_roundtrip();
    shadow_roundtrip();
    bad_offset();
    count_limits();
    rejects_unsupported_lines_and_planes();
    col4();
    return 0;
}
