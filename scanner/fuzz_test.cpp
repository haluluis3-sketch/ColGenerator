#include "verified.h"
#include <cassert>
#include <cstdint>
#include <random>
#include <vector>
#include <iostream>
static void put32(std::vector<uint8_t>& b,size_t p,uint32_t v){for(int i=0;i<4;i++)b[p+i]=uint8_t(v>>(i*8));}
int main(){std::mt19937 rng(0xC0111510);std::vector<uint8_t> seed(120);seed[0]='C';seed[1]='O';seed[2]='L';seed[3]='3';put32(seed,4,112);seed[8]='f';auto base=ncs2::scan(seed);assert(base.errors.empty()&&base.models.size()==1&&base.models[0].decoded);for(int n=0;n<12000;n++){auto b=seed;int changes=1+int(rng()%12);for(int j=0;j<changes;j++){if(b.empty())break;size_t p=rng()%b.size();b[p]=uint8_t(rng());}if(n%7==0)b.resize(rng()%160);if(n%13==0)b.insert(b.end(),size_t(rng()%80),uint8_t(rng()));auto a=ncs2::scan(b);auto c=ncs2::scan(b);assert(a.errors==c.errors);assert(a.models.size()==c.models.size());for(size_t i=0;i<a.models.size();i++){assert(a.models[i].decoded==c.models[i].decoded);assert(a.models[i].faces.size()==c.models[i].faces.size());}}std::cout<<"12000 deterministic mutation cases passed\n";}
