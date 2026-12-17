#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <dlfcn.h>
int main(int argc,char** argv){
    if(argc!=3)return 2;auto module=dlopen(argv[1],RTLD_NOW|RTLD_LOCAL);if(!module)return 2;
    auto adler=reinterpret_cast<std::uint32_t(*)(char*,unsigned)>(dlsym(module,"_ZN10Encryption7Adler32EPcj"));
    auto encode=reinterpret_cast<const std::uint32_t*(*)(const std::uint32_t*,std::uint32_t*,unsigned long)>(dlsym(module,"_ZN10Encryption21EncodeDressStringWideEPKwPwm"));if(!adler||!encode)return 2;
    std::vector<std::vector<std::uint32_t>> inputs={{},{'a','c','c','o','u','n','t','|','1','|','0','|','1','0','0'},{0x4e2d,0x6587,0xd7ff,0xe000,0xffff},{0x10000,0x1d11e,0x1f600,0x10ffff},std::vector<std::uint32_t>(249,'A'),std::vector<std::uint32_t>(250,0x4e2d)};
    FILE* output=std::fopen(argv[2],"wb");if(!output)return 2;std::fwrite("NXCSH001",1,8,output);std::uint32_t cases=inputs.size();std::fwrite(&cases,4,1,output);
    for(unsigned trial=0;trial<inputs.size();++trial){auto& source=inputs[trial];std::vector<std::uint16_t> utf16;for(auto c:source)if(c<=0xffff)utf16.push_back(static_cast<std::uint16_t>(c));else{c-=0x10000;utf16.push_back(static_cast<std::uint16_t>(0xd800+(c>>10)));utf16.push_back(static_cast<std::uint16_t>(0xdc00+(c&1023)));}
        auto length=static_cast<std::uint32_t>(source.size());auto units=static_cast<std::uint32_t>(utf16.size());source.push_back(0);std::vector<std::uint32_t> encoded(4*length+1);std::srand(71+trial);encode(source.data(),encoded.data(),0x1b1bde64u);auto checksum=adler(reinterpret_cast<char*>(source.data()),2*length);
        std::fwrite(&units,4,1,output);std::fwrite(utf16.data(),2,utf16.size(),output);std::uint32_t bytes=4*length;std::fwrite(&bytes,4,1,output);for(auto c:encoded){char byte=static_cast<char>(c);std::fwrite(&byte,1,1,output);}std::fwrite(&checksum,4,1,output);
    }std::fclose(output);dlclose(module);std::puts("Original NX UTF32 cash vectors generated (ASCII/BMP/surrogate pairs/capacity boundaries)");return 0;
}
