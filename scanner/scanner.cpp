#include "scanner.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
namespace ncs { namespace {
struct R {
 const std::vector<uint8_t>& b; uint64_t lo,hi;
 bool has(uint64_t p,uint64_t n) const {return p>=lo&&p<=hi&&n<=hi-p;}
 uint8_t u8(uint64_t p) const {if(!has(p,1))throw std::out_of_range("byte");return b[size_t(p)];}
 uint16_t u16(uint64_t p) const {return uint16_t(u8(p))|(uint16_t(u8(p+1))<<8);}
 uint32_t u32(uint64_t p) const {return uint32_t(u16(p))|(uint32_t(u16(p+2))<<16);}
 float f32(uint64_t p) const {uint32_t x=u32(p);float f;std::memcpy(&f,&x,4);return f;}
 uint64_t off(uint64_t base,uint32_t x) const {uint64_t p=base+4+uint64_t(x);return x&&has(p,0)?p:0;}
 bool array(uint64_t p,uint64_t count,uint64_t stride) const {return stride&&count<=(hi-lo)/stride&&has(p,count*stride);}
};
void issue(Model& m,const char* c,uint64_t p){m.issues.push_back({c,p});}
void parse(Model& m,const R& r,uint64_t p){
 const bool v3=m.magic=="COL3"; const uint64_t header=v3?120:108;
 if(!r.has(p,header))throw std::out_of_range("header");
 m.modelId=r.u16(p+30);m.spheres=r.u16(p+72);m.boxes=r.u16(p+74);uint16_t nf=r.u16(p+76);m.lines=r.u8(p+78);m.flags=r.u32(p+80);
 uint64_t sp=r.off(p,r.u32(p+84)),bp=r.off(p,r.u32(p+88)),lp=r.off(p,r.u32(p+92)),vp=r.off(p,r.u32(p+96)),fp=r.off(p,r.u32(p+100));
 if(m.spheres&&(!sp||!r.array(sp,m.spheres,20)))throw std::out_of_range("spheres");
 if(m.boxes&&(!bp||!r.array(bp,m.boxes,28)))throw std::out_of_range("boxes");
 if(m.lines)issue(m,lp?"LINES_OPAQUE":"LINES_INVALID_OFFSET",p+92);
 if(r.u32(p+104))issue(m,"TRIANGLE_PLANES_OPAQUE",p+104);
 if(nf){
  if(!fp||!vp||!r.array(fp,nf,8))throw std::out_of_range("faces");
  uint32_t maxidx=0;
  for(uint32_t i=0;i<nf;i++){uint64_t at=fp+uint64_t(i)*8;Face f{r.u16(at),r.u16(at+2),r.u16(at+4),r.u8(at+6),r.u8(at+7)};m.faces.push_back(f);maxidx=std::max<uint32_t>(maxidx,std::max({f.a,f.b,f.c}));}
  if(!r.array(vp,uint64_t(maxidx)+1,6))throw std::out_of_range("vertices");
  for(uint32_t i=0;i<=maxidx;i++)for(int axis=0;axis<3;axis++)m.vertices.push_back(int16_t(r.u16(vp+uint64_t(i)*6+axis*2)));
  issue(m,"VERTEX_COUNT_INFERRED",vp);
 }
 if(m.flags&8){
  if(!fp||fp<p+4||!r.has(fp-4,4))throw std::out_of_range("group count");
  uint32_t count=r.u32(fp-4);uint64_t available=fp-4-p;
  if(count>available/28)throw std::out_of_range("group size");
  uint64_t gp=fp-4-uint64_t(count)*28;
  for(uint32_t i=0;i<count;i++){uint64_t at=gp+uint64_t(i)*28;Group g{};for(int j=0;j<3;j++){g.min[j]=r.f32(at+j*4);g.max[j]=r.f32(at+12+j*4);}g.first=r.u16(at+24);g.last=r.u16(at+26);if(g.first>g.last||g.last>=nf)issue(m,"GROUP_FACE_RANGE",at+24);m.groups.push_back(g);}
 }
 if(v3){
  uint32_t count=r.u32(p+108);uint64_t sv=r.off(p,r.u32(p+112)),sf=r.off(p,r.u32(p+116));
  if(count){if(!sv||!sf||!r.array(sf,count,8))throw std::out_of_range("shadow faces");uint32_t maxidx=0;
   for(uint32_t i=0;i<count;i++){uint64_t at=sf+uint64_t(i)*8;Face f{r.u16(at),r.u16(at+2),r.u16(at+4),r.u8(at+6),r.u8(at+7)};m.shadowFaces.push_back(f);maxidx=std::max<uint32_t>(maxidx,std::max({f.a,f.b,f.c}));}
   if(!r.array(sv,uint64_t(maxidx)+1,6))throw std::out_of_range("shadow vertices");
   for(uint32_t i=0;i<=maxidx;i++)for(int axis=0;axis<3;axis++)m.shadowVertices.push_back(int16_t(r.u16(sv+uint64_t(i)*6+axis*2)));
   issue(m,"SHADOW_VERTEX_COUNT_INFERRED",sv);
  }else if((m.flags&16)||sv||sf)issue(m,"SHADOW_METADATA_INCONSISTENT",p+108);
 }
 m.decoded=true;
}
}
Report scan(const std::vector<uint8_t>& bytes){Report out;R all{bytes,0,bytes.size()};uint64_t p=0;
 while(p<bytes.size()){
  if(!all.has(p,8)){out.complete=false;out.issues.push_back({"TRUNCATED_RECORD",p});break;}
  std::string magic;for(int i=0;i<4;i++)magic.push_back(char(all.u8(p+i)));
  if(magic!="COL2"&&magic!="COL3"&&magic!="COLL"&&magic!="COL4"){out.complete=false;out.issues.push_back({"UNKNOWN_FOURCC",p});break;}
  uint64_t length=uint64_t(all.u32(p+4))+8;
  if(length<72||!all.has(p,length)){out.complete=false;out.issues.push_back({"BAD_RECORD_LENGTH",p+4});break;}
  Model m;m.magic=magic;m.start=p;m.length=length;
  for(int i=0;i<22;i++){char c=char(all.u8(p+8+i));if(!c)break;m.name.push_back(c);}
  if(magic=="COLL"||magic=="COL4")issue(m,"FORMAT_NOT_DECODED",p);
  else {try{R r{bytes,p,p+length};parse(m,r,p);}catch(const std::exception&){issue(m,"MALFORMED_PAYLOAD",p);out.complete=false;}}
  out.models.push_back(std::move(m));p+=length;
 }return out;
}
}
