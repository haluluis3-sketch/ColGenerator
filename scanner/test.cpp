#include "scanner.h"
#include <cassert>
#include <vector>
static void u32(std::vector<uint8_t>& b,size_t p,uint32_t x){for(int i=0;i<4;i++)b[p+i]=uint8_t(x>>(8*i));}
int main(){std::vector<uint8_t> b(108);b[0]='C';b[1]='O';b[2]='L';b[3]='2';u32(b,4,100);b[8]='a';auto r=ncs::scan(b);assert(r.complete&&r.models.size()==1&&r.models[0].decoded&&r.models[0].name=="a");b[0]='X';r=ncs::scan(b);assert(!r.complete&&r.models.empty());b[0]='C';u32(b,4,9999);r=ncs::scan(b);assert(!r.complete);return 0;}
