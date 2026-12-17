#include "codec.hpp"
#include <dlfcn.h>
#include <cstdio>
#include <cstring>
#include <vector>
#include <algorithm>

static unsigned cases = 0;
static bool equal(const void* a, const void* b, std::size_t n, const char* what) {
    ++cases;
    if (std::memcmp(a, b, n)) { std::fprintf(stderr, "%s differs (case %u)\n", what, cases); return false; }
    return true;
}
int main(int argc, char** argv) {
    if (argc < 2 || argc > 4) return 2;
    FILE* fixture = argc >= 3 ? std::fopen(argv[2], "wb") : nullptr;
    if (argc >= 3 && !fixture) return 2;
    if (fixture) std::fwrite("NXREF001", 1, 8, fixture);
    void* module = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!module) { std::fprintf(stderr, "%s\n", dlerror()); return 2; }
    typedef const char* (*Narrow)(const char*, char*, unsigned long);
    typedef const std::uint32_t* (*Wide)(const std::uint32_t*, std::uint32_t*, unsigned long);
    typedef const std::uint32_t* (*WideDecode)(const std::uint32_t*, std::uint32_t*, unsigned long, std::uint32_t);
    auto adler = reinterpret_cast<std::uint32_t (*)(char*, unsigned)>(dlsym(module, "_ZN10Encryption7Adler32EPcj"));
    auto encode = reinterpret_cast<Narrow>(dlsym(module, "_ZN10Encryption17EncodeDressStringEPKcPcm"));
    auto decode = reinterpret_cast<Narrow>(dlsym(module, "_ZN10Encryption17DecodeDressStringEPKcPcm"));
    auto encode_wide = reinterpret_cast<Wide>(dlsym(module, "_ZN10Encryption21EncodeDressStringWideEPKwPwm"));
    auto decode_wide = reinterpret_cast<WideDecode>(dlsym(module, "_ZN10Encryption21DecodeDressStringWideEPKwPwm"));
    if (!adler || !encode || !decode || !encode_wide || !decode_wide) return 2;
    void* candidate=argc==4?dlopen(argv[3],RTLD_NOW|RTLD_LOCAL):nullptr;
    if(argc==4&&!candidate){std::fprintf(stderr,"%s\n",dlerror());return 2;}
    auto port_adler=candidate?reinterpret_cast<std::uint32_t(*)(char*,unsigned)>(dlsym(candidate,"_ZN10Encryption7Adler32EPcj")):nullptr;
    auto port_encode=candidate?reinterpret_cast<Narrow>(dlsym(candidate,"_ZN10Encryption17EncodeDressStringEPKcPcm")):nullptr;
    auto port_decode=candidate?reinterpret_cast<Narrow>(dlsym(candidate,"_ZN10Encryption17DecodeDressStringEPKcPcm")):nullptr;
    auto port_encode_wide=candidate?reinterpret_cast<Wide>(dlsym(candidate,"_ZN10Encryption21EncodeDressStringWideEPKwPwm")):nullptr;
    auto port_decode_wide=candidate?reinterpret_cast<WideDecode>(dlsym(candidate,"_ZN10Encryption21DecodeDressStringWideEPKwPwm")):nullptr;
    if(candidate&&(!port_adler||!port_encode||!port_decode||!port_encode_wide||!port_decode_wide))return 2;
    std::vector<char> input(24000);
    for (std::size_t i=0; i<input.size(); ++i) input[i]=static_cast<char>(i*113u+71u);
    const unsigned lengths[] = {0,1,2,3,4,19,127,255,1024,5549,5550,5551,5552,11099,11100,11101};
    for (unsigned length : lengths) { auto a=adler(input.data(),length), b=candidate?port_adler(input.data(),length):dnf::nx::adler32(input.data(),length); if(!equal(&a,&b,4,"Adler32")) return 1; if(fixture){std::fwrite(&length,4,1,fixture);std::fwrite(&a,4,1,fixture);} }
    for (unsigned trial=0; trial<256; ++trial) {
        std::uint32_t key=trial*0x81234567u;
        char narrow[260]={};
        std::uint32_t wide[260]={};
        unsigned length=trial%259;
        for(unsigned i=0;i<length;++i) {narrow[i]=static_cast<char>(1+(i*31u+trial)%255);wide[i]=1+(i*131u+trial*7919u)%65535;}
        char one[2100]={},two[2100]={},plain1[260]={},plain2[260]={};
        std::srand(trial);encode(narrow,one,key);std::srand(trial);if(candidate)port_encode(narrow,two,key);else dnf::nx::encode(narrow,two,key);
        if(!equal(one,two,2*length+1,"EncodeDressString"))return 1;
        decode(one,plain1,key);if(candidate)port_decode(two,plain2,key);else dnf::nx::decode(two,plain2,key);
        if(!equal(plain1,plain2,length+1,"DecodeDressString") || !equal(narrow,plain2,length+1,"Narrow round trip"))return 1;
        std::uint32_t wone[2100]={},wtwo[2100]={},wp1[260]={},wp2[260]={};
        std::srand(trial);encode_wide(wide,wone,key);std::srand(trial);if(candidate)port_encode_wide(wide,wtwo,key);else dnf::nx::encode_wide(wide,wtwo,key);
        if(!equal(wone,wtwo,(4*length+1)*4,"EncodeDressStringWide"))return 1;
        std::uint32_t spill=0xa5a50000u+trial;
        decode_wide(wone,wp1,key,spill);if(candidate)port_decode_wide(wtwo,wp2,key,spill);else dnf::nx::decode_wide(wtwo,wp2,key,spill);
        if(!equal(wp1,wp2,(length+1)*4,"DecodeDressStringWide caller word"))return 1;
        if(fixture){std::fwrite(one,1,2*length+1,fixture);std::fwrite(wone,4,4*length+1,fixture);std::fwrite(wp1,4,length+1,fixture);}
    }
    if(fixture)std::fclose(fixture);
    std::printf("NX vendor-oracle comparisons passed: %u (%s)\n",cases,candidate?"actual Linux shared library":"source core");
    if(candidate)dlclose(candidate);
    dlclose(module);
    return 0;
}
