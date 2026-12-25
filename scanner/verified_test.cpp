#include "verified.h"
#include <cassert>
#include <iostream>
static void u16(std::vector<uint8_t>& b,size_t p,uint16_t v){b[p]=v&255;b[p+1]=v>>8;}
static void u32(std::vector<uint8_t>& b,size_t p,uint32_t v){u16(b,p,v&65535);u16(b,p+2,v>>16);}
static std::vector<uint8_t> fixture(){std::vector<uint8_t> b(176);b[0]='C';b[1]='O';b[2]='L';b[3]='3';u32(b,4,168);b[8]='t';u16(b,76,1);u32(b,96,116);u32(b,100,136);u16(b,120,128);u16(b,126,128);u16(b,132,128);u16(b,140,0);u16(b,142,1);u16(b,144,2);return b;}
int main(){auto b=fixture();auto r=ncs2::scan(b);assert(r.errors.empty()&&r.models.size()==1&&r.models[0].decoded);assert(r.models[0].vertices.size()==3);assert(r.models[0].vertices[0].x==1);b[140]=255;b[141]=255;r=ncs2::scan(b);assert(!r.models[0].decoded);b=fixture();u32(b,4,10000);r=ncs2::scan(b);assert(!r.errors.empty());std::cout<<"3 regression cases passed\n";}
