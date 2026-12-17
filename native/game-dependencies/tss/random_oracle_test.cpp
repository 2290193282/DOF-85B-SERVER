#include "glibc_random.hpp"
#include <cstdlib>
#include <cstdio>
int main(){const unsigned seeds[]={0,1,2,2147483647u,2147483648u,0xffffffffu,0x81234567u};unsigned checks=0;for(auto seed:seeds){std::srand(seed);dnf::tss::Random port(seed);for(unsigned i=0;i<10000;++i){if(std::rand()!=port.next()){std::fprintf(stderr,"random mismatch seed=%u index=%u\n",seed,i);return 1;}++checks;}}std::printf("glibc random oracle comparisons passed: %u\n",checks);return 0;}
