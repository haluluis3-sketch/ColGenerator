#pragma once
#include <cstdint>
#include <string>
#include <vector>
namespace ncs {
struct Issue { std::string code; uint64_t offset; };
struct Face { uint16_t a,b,c; uint8_t material,light; };
struct Group { float min[3],max[3]; uint16_t first,last; };
struct Model {
 std::string magic,name; uint64_t start=0,length=0; uint16_t modelId=0;
 uint32_t flags=0; uint16_t spheres=0,boxes=0,lines=0;
 std::vector<Face> faces,shadowFaces; std::vector<Group> groups;
 std::vector<int16_t> vertices,shadowVertices;
 std::vector<Issue> issues;
 bool decoded=false;
};
struct Report { std::vector<Model> models; std::vector<Issue> issues; bool complete=true; };
Report scan(const std::vector<uint8_t>& bytes);
}
