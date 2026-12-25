#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <stdexcept>
#include <cstring>
#include <algorithm>
namespace ncs2 {
struct Vec { float x,y,z; };
struct Surface { uint8_t material,flags,brightness,light; };
struct Sphere { Vec center; float radius; Surface surface; };
struct Box { Vec min,max; Surface surface; };
struct Face { uint16_t a,b,c; uint8_t material,light; };
struct Group { Vec min,max; uint16_t first,last; };
struct Model { std::string version,name; uint64_t start,size; uint32_t flags; std::vector<Sphere> spheres; std::vector<Box> boxes; std::vector<Vec> vertices,shadowVertices; std::vector<Face> faces,shadowFaces; std::vector<Group> groups; std::vector<std::string> warnings; bool decoded=false; };
struct Report { std::vector<Model> models; std::vector<std::string> errors; };
struct Reader {
 const std::vector<uint8_t>& b; uint64_t begin,end;
 bool has(uint64_t p,uint64_t n) const {return p>=begin && p<=end && n<=end-p;}
 uint8_t u8(uint64_t p) const {if(!has(p,1))throw std::runtime_error("truncated byte");return b[size_t(p)];}
 uint16_t u16(uint64_t p) const {return uint16_t(u8(p)) | uint16_t(u8(p+1))<<8;}
 uint32_t u32(uint64_t p) const {return uint32_t(u16(p)) | uint32_t(u16(p+2))<<16;}
 float f32(uint64_t p) const {uint32_t v=u32(p);float f;std::memcpy(&f,&v,4);return f;}
 Vec vec(uint64_t p) const {return {f32(p),f32(p+4),f32(p+8)};}
 Vec packed(uint64_t p) const {return {int16_t(u16(p))/128.f,int16_t(u16(p+2))/128.f,int16_t(u16(p+4))/128.f};}
 Surface surface(uint64_t p) const {return {u8(p),u8(p+1),u8(p+2),u8(p+3)};}
 uint64_t off(uint64_t base,uint32_t raw) const {if(!raw)return 0;uint64_t p=base+4+uint64_t(raw);if(!has(p,0))throw std::runtime_error("offset outside record");return p;}
 void array(uint64_t p,uint64_t count,uint64_t stride) const {if(!p || !stride || count>(end-begin)/stride || !has(p,count*stride))throw std::runtime_error("array outside record");}
};
inline Report scan(const std::vector<uint8_t>& bytes){
 Report result; Reader all{bytes,0,bytes.size()}; uint64_t pos=0;
 while(pos<bytes.size()){
  if(!all.has(pos,8)){result.errors.push_back("truncated record header");break;}
  std::string magic;for(int i=0;i<4;i++)magic+=char(all.u8(pos+i));
  if(magic!="COL2"&&magic!="COL3"&&magic!="COLL"&&magic!="COL4"){result.errors.push_back("unknown FourCC");break;}
  uint64_t len=uint64_t(all.u32(pos+4))+8;
  if(len<72||!all.has(pos,len)){result.errors.push_back("invalid record length");break;}
  Reader r{bytes,pos,pos+len}; Model m{};m.version=magic;m.start=pos;m.size=len;
  for(int i=0;i<22;i++){char c=char(r.u8(pos+8+i));if(!c)break;m.name+=c;}
  try {
   if(magic=="COLL"||magic=="COL4")m.warnings.push_back("recognized but not decoded");
   else {
    uint64_t h=magic=="COL3"?120:108;if(!r.has(pos,h))throw std::runtime_error("short version header");
    uint16_t ns=r.u16(pos+72),nb=r.u16(pos+74),nf=r.u16(pos+76);uint8_t nl=r.u8(pos+78);m.flags=r.u32(pos+80);
    uint64_t sp=r.off(pos,r.u32(pos+84)),bp=r.off(pos,r.u32(pos+88)),lp=r.off(pos,r.u32(pos+92)),vp=r.off(pos,r.u32(pos+96)),fp=r.off(pos,r.u32(pos+100));
    if(ns){r.array(sp,ns,20);for(uint32_t i=0;i<ns;i++){auto p=sp+i*20;m.spheres.push_back({r.vec(p),r.f32(p+12),r.surface(p+16)});}}
    if(nb){r.array(bp,nb,28);for(uint32_t i=0;i<nb;i++){auto p=bp+i*28;m.boxes.push_back({r.vec(p),r.vec(p+12),r.surface(p+24)});}}
    if(nl)m.warnings.push_back(lp?"lines/cones opaque":"lines/cones missing offset");
    if(r.u32(pos+104))m.warnings.push_back("triangle planes opaque");
    if(nf){r.array(fp,nf,8);uint32_t mx=0;for(uint32_t i=0;i<nf;i++){auto p=fp+i*8;Face f{r.u16(p),r.u16(p+2),r.u16(p+4),r.u8(p+6),r.u8(p+7)};m.faces.push_back(f);mx=std::max<uint32_t>(mx,std::max({f.a,f.b,f.c}));}r.array(vp,uint64_t(mx)+1,6);for(uint32_t i=0;i<=mx;i++)m.vertices.push_back(r.packed(vp+uint64_t(i)*6));m.warnings.push_back("vertex count inferred from faces");}
    if(m.flags&8){if(!fp||fp<pos+4||!r.has(fp-4,4))throw std::runtime_error("face group count invalid");uint32_t n=r.u32(fp-4);if(n>(fp-4-pos)/28)throw std::runtime_error("face groups overflow");uint64_t gp=fp-4-uint64_t(n)*28;r.array(gp,n,28);for(uint32_t i=0;i<n;i++){auto p=gp+uint64_t(i)*28;Group g{r.vec(p),r.vec(p+12),r.u16(p+24),r.u16(p+26)};if(g.first>g.last||g.last>=nf)throw std::runtime_error("face group index invalid");m.groups.push_back(g);}}
    if(magic=="COL3"){uint32_t n=r.u32(pos+108);uint64_t sv=r.off(pos,r.u32(pos+112)),sf=r.off(pos,r.u32(pos+116));if(n){r.array(sf,n,8);uint32_t mx=0;for(uint32_t i=0;i<n;i++){auto p=sf+uint64_t(i)*8;Face f{r.u16(p),r.u16(p+2),r.u16(p+4),r.u8(p+6),r.u8(p+7)};m.shadowFaces.push_back(f);mx=std::max<uint32_t>(mx,std::max({f.a,f.b,f.c}));}r.array(sv,uint64_t(mx)+1,6);for(uint32_t i=0;i<=mx;i++)m.shadowVertices.push_back(r.packed(sv+uint64_t(i)*6));}else if(sv||sf||(m.flags&16))m.warnings.push_back("shadow metadata inconsistent");}
    m.decoded=true;
   }
  }catch(const std::exception& e){m.warnings.push_back(std::string("decode failed: ")+e.what());}
  result.models.push_back(std::move(m));pos+=len;
 }
 return result;
}
}
