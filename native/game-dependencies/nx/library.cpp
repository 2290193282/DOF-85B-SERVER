#include "codec.hpp"
#include <cwchar>
#include <cerrno>
#include <limits>

#if defined(_WIN32)
#define NX_EXPORT __declspec(dllexport)
#else
#define NX_EXPORT __attribute__((visibility("default")))
#endif

class NX_EXPORT Encryption {
public:
    static std::uint32_t Adler32(char*, unsigned);
    static const char* EncodeDressString(const char*, char*, unsigned long);
    static const char* DecodeDressString(const char*, char*, unsigned long);
    static const wchar_t* EncodeDressStringWide(const wchar_t*, wchar_t*, unsigned long);
    static const wchar_t* DecodeDressStringWide(const wchar_t*, wchar_t*, unsigned long);
};

std::uint32_t Encryption::Adler32(char* input, unsigned length) {
    return dnf::nx::adler32(input, length);
}
const char* Encryption::EncodeDressString(const char* input, char* output, unsigned long key) {
    return dnf::nx::encode(input, output, static_cast<std::uint32_t>(key));
}
const char* Encryption::DecodeDressString(const char* input, char* output, unsigned long key) {
    return dnf::nx::decode(input, output, static_cast<std::uint32_t>(key));
}
const wchar_t* Encryption::EncodeDressStringWide(const wchar_t* input, wchar_t* output, unsigned long key) {
    return dnf::nx::encode_wide(input, output, static_cast<std::uint32_t>(key));
}
extern "C"
#ifndef _WIN32
__attribute__((visibility("hidden")))
#endif
const wchar_t* dnf_nx_decode_wide_native(const wchar_t* input, wchar_t* output,
                                                   std::uint32_t key, std::uint32_t caller_word) {
    return dnf::nx::decode_wide(input, output, key, caller_word);
}
#if !defined(__i386__)
#error The vendor SDK ABI is i386; its caller-word decoder cannot use another ABI.
#endif
extern "C" NX_EXPORT int dnf_nx_encode_cash_utf16(const std::uint16_t* input,unsigned units,char* output,unsigned capacity,std::uint32_t key,std::uint32_t* checksum){
    if(!input||!output||!checksum||!capacity){errno=EINVAL;return -1;}unsigned count=0;
    for(unsigned i=0;i<units&&input[i];++i){std::uint16_t c=input[i];if(c>=0xd800&&c<=0xdbff){if(i+1>=units||input[i+1]<0xdc00||input[i+1]>0xdfff){errno=EILSEQ;return -1;}++i;}else if(c>=0xdc00&&c<=0xdfff){errno=EILSEQ;return -1;}if(++count>(capacity-1)/4){errno=ERANGE;return -1;}}
    if(count>std::numeric_limits<std::size_t>::max()/4-1){errno=ENOMEM;return -1;}
    auto words=static_cast<std::uint32_t*>(std::malloc((static_cast<std::size_t>(count)+1)*4));if(!words){errno=ENOMEM;return -1;}
    unsigned index=0;for(unsigned i=0;i<units&&input[i];++i){std::uint32_t c=input[i];if(c>=0xd800&&c<=0xdbff){c=0x10000u+((c-0xd800u)<<10)+(input[++i]-0xdc00u);}words[index++]=c;}words[index]=0;
    *checksum=dnf::nx::adler32(reinterpret_cast<const char*>(words),2*index);dnf::nx::encode_wide(words,output,key);std::free(words);return 0;
}
