#include "colgen/dff/dff_geometry_intake.hpp"

#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

namespace {
using Bytes = std::vector<std::uint8_t>;
void u16(Bytes& o, std::uint16_t v) { o.push_back(static_cast<std::uint8_t>(v)); o.push_back(static_cast<std::uint8_t>(v >> 8U)); }
void u32(Bytes& o, std::uint32_t v) { for (unsigned i=0;i<4U;++i) o.push_back(static_cast<std::uint8_t>(v >> (i*8U))); }
void f32(Bytes& o, float v) { u32(o, std::bit_cast<std::uint32_t>(v)); }
Bytes chunk(std::uint32_t type, const Bytes& p) { Bytes o; u32(o,type); u32(o,static_cast<std::uint32_t>(p.size())); u32(o,0x1803ffffU); o.insert(o.end(),p.begin(),p.end()); return o; }
void append(Bytes& o,const Bytes& v) { o.insert(o.end(),v.begin(),v.end()); }
Bytes make_fixture() {
    Bytes fs; u32(fs,1U);
    for(float v:{1.F,0.F,0.F,0.F,1.F,0.F,0.F,0.F,1.F,4.F,5.F,6.F}) f32(fs,v);
    u32(fs,0xffffffffU); u32(fs,0U);
    Bytes gs; u16(gs,0U); gs.push_back(0U); gs.push_back(0U); u32(gs,1U); u32(gs,3U); u32(gs,1U);
    u16(gs,1U); u16(gs,0U); u16(gs,0U); u16(gs,2U);
    for(float v:{0.F,0.F,0.F,1.F}) f32(gs,v);
    u32(gs,1U); u32(gs,0U);
    for(float v:{0.F,0.F,0.F,1.F,0.F,0.F,0.F,1.F,0.F}) f32(gs,v);
    Bytes ms; u32(ms,0U); for(unsigned i=0;i<4U;++i) ms.push_back(255U);
    u32(ms,0U); u32(ms,0U); f32(ms,1.F); f32(ms,1.F); f32(ms,1.F);
    Bytes mls; u32(mls,1U); u32(mls,0xffffffffU);
    Bytes mlp; append(mlp,chunk(1U,mls)); append(mlp,chunk(7U,chunk(1U,ms)));
    Bytes bm; u32(bm,0U); u32(bm,1U); u32(bm,3U); u32(bm,3U); u32(bm,0U); u32(bm,0U); u32(bm,1U); u32(bm,2U);
    Bytes ext; append(ext,chunk(0x50eU,bm));
    Bytes gp; append(gp,chunk(1U,gs)); append(gp,chunk(8U,mlp)); append(gp,chunk(3U,ext));
    Bytes gls; u32(gls,1U); Bytes glp; append(glp,chunk(1U,gls)); append(glp,chunk(15U,gp));
    Bytes as; u32(as,0U); u32(as,0U); u32(as,0U); u32(as,0U);
    Bytes cs; u32(cs,1U); u32(cs,0U); u32(cs,0U);
    Bytes cp; append(cp,chunk(1U,cs)); append(cp,chunk(14U,chunk(1U,fs))); append(cp,chunk(26U,glp)); append(cp,chunk(20U,chunk(1U,as)));
    return chunk(16U,cp);
}
bool expect(bool v,const char* m) { if(!v) std::cerr<<"FAIL: "<<m<<"\n"; return v; }
}
int main() {
    const Bytes bytes=make_fixture();
    const auto result=colgen::dff::intake_dff_geometry(bytes,"intake_fixture.dff");
    bool ok=true;
    ok &= expect(result.ok && result.source!=nullptr,"DFF parser creates an immutable M1 source");
    if(result.ok && result.source) {
        const auto& source=*result.source;
        const auto& g=source.geometry();
        ok &= expect(source.descriptor().source_content_sha256==colgen::geometry::compute_sha256_hex(bytes.data(),bytes.size()),"source SHA-256 is computed from exact input bytes");
        ok &= expect(source.descriptor().source_byte_size==bytes.size(),"source byte size is exact");
        ok &= expect(g.geometries.size()==1U && g.geometries[0].geometry_index==0U,"Geometry index and identity are retained");
        ok &= expect(g.geometries[0].vertex_count==3U && g.geometries[0].triangle_count==1U,"Geometry source ranges are retained");
        ok &= expect(g.atomics.size()==1U && g.atomics[0].atomic_index==0U && g.atomics[0].geometry_index==0U && g.atomics[0].frame_id==0,"Atomic-to-Geometry and Frame identity are retained");
        ok &= expect(g.vertices.size()==3U && g.vertices[1].x==1.0 && g.vertices[2].y==1.0,"Source positions exactly match decoded float values");
        ok &= expect(g.triangles.size()==1U && g.triangles[0].i0==0U && g.triangles[0].i1==1U && g.triangles[0].i2==2U,"BinMesh triangle indices exactly match decoded indices");
        ok &= expect(g.frames.size()==1U && g.frames[0].local_transform.m[12]==4.0 && g.frames[0].local_transform.m[13]==5.0 && g.frames[0].local_transform.m[14]==6.0,"Frame local transform is retained without applying it to source vertices");
    }
    const Bytes invalid{0U,1U,2U};
    const auto rejected=colgen::dff::intake_dff_geometry(invalid,"bad.dff");
    ok &= expect(!rejected.ok && !rejected.error.empty(),"malformed DFF fails closed");
    return ok ? EXIT_SUCCESS : EXIT_FAILURE;
}
