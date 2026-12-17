#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static unsigned checks=0;
static bool check(bool ok,const char* what){++checks;if(!ok)std::fprintf(stderr,"%s failed at check %u\n",what,checks);return ok;}
static int alias(unsigned value){const char* alphabet="VEBLUSHJIYONG104PM78W6XZQATF5CR3V";for(int i=0;i<32;++i)if(value==unsigned(alphabet[i]))return i%16;return -1;}
int main(int argc,char** argv){
    if(argc!=3&&argc!=4)return 2;
    HMODULE dll=LoadLibraryA(argv[1]);if(!dll){std::fprintf(stderr,"LoadLibrary: %lu\n",GetLastError());return 2;}
    typedef const char* (*Narrow)(const char*,char*,unsigned long);
    typedef const wchar_t* (*Wide)(const wchar_t*,wchar_t*,unsigned long);
    typedef const wchar_t* (*WideDecode)(const wchar_t*,wchar_t*,unsigned long,std::uint32_t);
    auto adler=reinterpret_cast<std::uint32_t(*)(char*,unsigned)>(GetProcAddress(dll,"_ZN10Encryption7Adler32EPcj"));
    auto encode=reinterpret_cast<Narrow>(GetProcAddress(dll,"_ZN10Encryption17EncodeDressStringEPKcPcm"));
    auto decode=reinterpret_cast<Narrow>(GetProcAddress(dll,"_ZN10Encryption17DecodeDressStringEPKcPcm"));
    auto encode_wide=reinterpret_cast<Wide>(GetProcAddress(dll,"_ZN10Encryption21EncodeDressStringWideEPKwPwm"));
    auto decode_wide=reinterpret_cast<WideDecode>(GetProcAddress(dll,"_ZN10Encryption21DecodeDressStringWideEPKwPwm"));
    if(!check(adler&&encode&&decode&&encode_wide&&decode_wide,"five exact exports"))return 1;
    FILE* fixture=std::fopen(argv[2],"rb");if(!fixture)return 2;
    char magic[8];if(std::fread(magic,1,8,fixture)!=8||std::memcmp(magic,"NXREF001",8))return 2;
    std::vector<char> input(24000);for(std::size_t i=0;i<input.size();++i)input[i]=static_cast<char>(i*113u+71u);
    for(unsigned i=0;i<16;++i){std::uint32_t length,expected;if(std::fread(&length,4,1,fixture)!=1||std::fread(&expected,4,1,fixture)!=1)return 2;if(!check(adler(input.data(),length)==expected,"Adler vendor fixture"))return 1;}
    for(unsigned trial=0;trial<256;++trial){
        unsigned length=trial%259;std::uint32_t key=trial*0x81234567u;
        char narrow[260]={};wchar_t wide[260]={};
        for(unsigned i=0;i<length;++i){narrow[i]=static_cast<char>(1+(i*31u+trial)%255);wide[i]=static_cast<wchar_t>(1+(i*131u+trial*7919u)%65535);}
        std::vector<char> expected(2*length+1);std::vector<std::uint32_t> expected_wide(4*length+1),expected_decode(length+1);
        if(std::fread(expected.data(),1,expected.size(),fixture)!=expected.size()||std::fread(expected_wide.data(),4,expected_wide.size(),fixture)!=expected_wide.size()||std::fread(expected_decode.data(),4,expected_decode.size(),fixture)!=expected_decode.size())return 2;
        char output[2100]={},plain[260]={};wchar_t woutput[2100]={},wplain[260]={},reference[2100]={};
        if(!check(encode(narrow,output,key)==output,"encode return pointer"))return 1;
        for(unsigned i=0;i<2*length;++i)if(!check(alias(static_cast<unsigned char>(output[i]))==alias(static_cast<unsigned char>(expected[i])),"narrow vendor encoding"))return 1;
        if(!check(output[2*length]==0,"narrow terminator"))return 1;
        decode(expected.data(),plain,key);if(!check(std::memcmp(narrow,plain,length+1)==0,"decode vendor ciphertext"))return 1;
        if(!check(encode_wide(wide,woutput,key)==woutput,"wide encode return pointer"))return 1;
        for(unsigned i=0;i<4*length;++i)if(!check(alias(woutput[i])==alias(expected_wide[i]),"wide vendor encoding"))return 1;
        if(!check(woutput[4*length]==0,"wide terminator"))return 1;
        for(unsigned i=0;i<expected_wide.size();++i)reference[i]=static_cast<wchar_t>(expected_wide[i]);
        decode_wide(reference,wplain,key,0xa5a50000u+trial);
        for(unsigned i=0;i<=length;++i)if(!check(wplain[i]==static_cast<wchar_t>(expected_decode[i]),"wide decode vendor caller-word fixture"))return 1;
    }
    if(!check(std::fgetc(fixture)==EOF,"fixture fully consumed"))return 1;
    std::fclose(fixture);
    if(argc==4){
        auto cash=reinterpret_cast<int(*)(const std::uint16_t*,unsigned,char*,unsigned,std::uint32_t,std::uint32_t*)>(GetProcAddress(dll,"dnf_nx_encode_cash_utf16"));if(!check(cash!=nullptr,"bounded UTF16 cash export"))return 1;
        FILE* vectors=std::fopen(argv[3],"rb");if(!vectors)return 2;char header[8];std::uint32_t count;if(std::fread(header,1,8,vectors)!=8||std::memcmp(header,"NXCSH001",8)||std::fread(&count,4,1,vectors)!=1)return 2;
        for(unsigned trial=0;trial<count;++trial){std::uint32_t units,length,expected_checksum;if(std::fread(&units,4,1,vectors)!=1||units>10000)return 2;std::vector<std::uint16_t> text(units+1,0);if(std::fread(text.data(),2,units,vectors)!=units||std::fread(&length,4,1,vectors)!=1||length>40000)return 2;std::vector<char> expected(length+1);if(std::fread(expected.data(),1,expected.size(),vectors)!=expected.size()||std::fread(&expected_checksum,4,1,vectors)!=1)return 2;
            std::vector<char> output(length+17,static_cast<char>(0xa5));std::uint32_t checksum=0;
            if(!check(cash(text.data(),units,output.data(),length+1,0x1b1bde64u,&checksum)==0,"cash bridge valid input")||!check(checksum==expected_checksum,"cash bridge original UTF32 checksum")||!check(output[length]==0,"cash terminator"))return 1;
            for(unsigned i=0;i<length;++i)if(!check(alias(static_cast<unsigned char>(output[i]))==alias(static_cast<unsigned char>(expected[i])),"cash original UTF32 cipher nibbles"))return 1;
            for(unsigned i=length+1;i<output.size();++i)if(!check(static_cast<unsigned char>(output[i])==0xa5,"cash output capacity guard"))return 1;
            if(length){std::fill(output.begin(),output.end(),static_cast<char>(0xa5));checksum=0xfeedbeefu;if(!check(cash(text.data(),units,output.data(),length,0x1b1bde64u,&checksum)==-1,"cash short capacity rejected")||!check(checksum==0xfeedbeefu,"failed cash checksum untouched"))return 1;for(char c:output)if(!check(static_cast<unsigned char>(c)==0xa5,"failed cash output untouched"))return 1;}
        }
        const std::uint16_t invalid[][2]={{0xd800,0},{0xdc00,0},{0xd800,'A'}};for(const auto& text:invalid){char out[32]={};std::uint32_t checksum=0;if(!check(cash(text,2,out,sizeof(out),1,&checksum)==-1,"unpaired UTF16 rejected"))return 1;}
        if(!check(std::fgetc(vectors)==EOF,"cash vectors fully consumed"))return 1;std::fclose(vectors);
    }
    FreeLibrary(dll);std::printf("Native Windows NX DLL vendor checks passed: %u\n",checks);return 0;
}
