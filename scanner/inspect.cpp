#include "verified.h"
#include <fstream>
#include <iostream>
#include <iterator>
int main(int argc,char**argv){if(argc!=2)return 2;std::ifstream in(argv[1],std::ios::binary);if(!in)return 2;std::vector<uint8_t> b((std::istreambuf_iterator<char>(in)),{});auto r=ncs2::scan(b);if(!r.errors.empty())return 3;for(const auto&m:r.models){if(!m.decoded)return 4;std::cout<<m.version<<'\t'<<m.spheres.size()<<'\t'<<m.boxes.size()<<'\t'<<m.faces.size()<<'\t'<<m.shadowFaces.size()<<'\t'<<m.groups.size()<<'\n';}return 0;}
