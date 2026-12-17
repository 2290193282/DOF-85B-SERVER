#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <sstream>
#include <stdexcept>
#include "elf_image.hpp"

extern "C" IMAGE_DOS_HEADER __ImageBase;
namespace dnf { namespace tss {
namespace {
#pragma pack(push,1)
struct Header { unsigned char ident[16];std::uint16_t type,machine;std::uint32_t version,entry,phoff,shoff,flags;std::uint16_t ehsize,phentsize,phnum,shentsize,shnum,shstrndx; };
struct Program {std::uint32_t type,offset,vaddr,paddr,filesz,memsz,flags,align;};
struct Section {std::uint32_t name,type,flags,addr,offset,size,link,info,align,entsize;};
struct Symbol32 {std::uint32_t name,value,size;unsigned char info,other;std::uint16_t shndx;};
struct Relocation {std::uint32_t offset,info;};
struct Dynamic {std::int32_t tag;std::uint32_t value;};
#pragma pack(pop)
void Require(bool ok,const char* message){if(!ok)throw std::runtime_error(message);}
DWORD Protect(std::uint32_t flags){if(flags&1)return(flags&2)?PAGE_EXECUTE_READWRITE:PAGE_EXECUTE_READ;if(flags&2)return PAGE_READWRITE;return PAGE_READONLY;}
bool OriginalDigest(const std::vector<unsigned char>& data){
    BCRYPT_ALG_HANDLE provider=nullptr;BCRYPT_HASH_HANDLE hash=nullptr;DWORD bytes=0,size=0;unsigned char digest[32];
    if(BCryptOpenAlgorithmProvider(&provider,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0)return false;
    bool ok=BCryptGetProperty(provider,BCRYPT_OBJECT_LENGTH,reinterpret_cast<PUCHAR>(&size),sizeof(size),&bytes,0)>=0;
    std::vector<unsigned char> object(size);
    if(ok)ok=BCryptCreateHash(provider,&hash,object.data(),size,nullptr,0,0)>=0;
    if(ok)ok=BCryptHashData(hash,const_cast<PUCHAR>(data.data()),static_cast<ULONG>(data.size()),0)>=0&&BCryptFinishHash(hash,digest,32,0)>=0;
    if(hash)BCryptDestroyHash(hash);BCryptCloseAlgorithmProvider(provider,0);
    static const unsigned char expected[]={0x8f,0x62,0x63,0xda,0xe6,0xfc,0xd1,0xeb,0x19,0xba,0xec,0xe6,0xf7,0xc9,0x40,0x8d,0x21,0x61,0xab,0xd1,0xa0,0x5b,0xd4,0x92,0xd3,0x98,0xd5,0xcb,0x77,0x83,0xd2,0xa7};
    return ok&&std::memcmp(digest,expected,32)==0;
}
}

std::wstring ModuleDirectory(){
    std::vector<wchar_t> path(32768);DWORD n=GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase),path.data(),static_cast<DWORD>(path.size()));
    Require(n&&n<path.size(),"cannot locate native SDK adapter");std::wstring result(path.data(),n);auto slash=result.find_last_of(L"\\/");Require(slash!=std::wstring::npos,"SDK directory unavailable");return result.substr(0,slash+1);
}
ElfImage::ElfImage():image_(nullptr),image_size_(0),symbols_(nullptr),symbol_count_(0),strings_(nullptr),strings_size_(0){static_assert(sizeof(void*)==4,"vendor SDK requires i386");}

void ElfImage::Load(const std::wstring& path){
    Require(!image_,"SDK image already loaded");FILE* input=_wfopen(path.c_str(),L"rb");Require(input!=nullptr,"vendor-tss-sdk.elf not found next to adapter");
    if(std::fseek(input,0,SEEK_END)!=0){std::fclose(input);throw std::runtime_error("cannot size vendor SDK");}
    long length=std::ftell(input);if(length<static_cast<long>(sizeof(Header))||length>64*1024*1024){std::fclose(input);throw std::runtime_error("invalid vendor SDK length");}
    std::rewind(input);file_.resize(length);bool read=std::fread(file_.data(),1,file_.size(),input)==file_.size();std::fclose(input);Require(read,"cannot read vendor SDK");
    Require(OriginalDigest(file_),"vendor SDK SHA-256 differs from the verified original");
    const Header& h=*reinterpret_cast<const Header*>(file_.data());
    Require(std::memcmp(h.ident,"\177ELF\1\1\1",7)==0&&h.type==3&&h.machine==3,"SDK must be little-endian i386 ET_DYN");
    Require(h.phentsize==sizeof(Program)&&h.shentsize==sizeof(Section),"invalid ELF table sizes");
    auto file_range=[&](std::uint32_t off,std::size_t n){Require(off<=file_.size()&&n<=file_.size()-off,"ELF range outside input");};
    file_range(h.phoff,std::size_t(h.phnum)*sizeof(Program));file_range(h.shoff,std::size_t(h.shnum)*sizeof(Section));
    auto programs=reinterpret_cast<const Program*>(file_.data()+h.phoff);auto sections=reinterpret_cast<const Section*>(file_.data()+h.shoff);
    for(unsigned i=0;i<h.phnum;++i){const Program& p=programs[i];Require(p.type!=7,"ELF TLS is unsupported by this pinned SDK adapter");if(p.type==1){Require(p.filesz<=p.memsz&&p.vaddr<64*1024*1024&&p.memsz<64*1024*1024-p.vaddr,"invalid load segment");file_range(p.offset,p.filesz);image_size_=(std::max)(image_size_,std::size_t(p.vaddr)+p.memsz);}}
    Require(image_size_>0,"SDK has no loadable segments");image_=static_cast<unsigned char*>(VirtualAlloc(nullptr,image_size_,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));Require(image_!=nullptr,"SDK image allocation failed");
    auto image_range=[&](std::uint32_t off,std::size_t n){Require(off<=image_size_&&n<=image_size_-off,"ELF range outside mapped image");};
    for(unsigned i=0;i<h.phnum;++i)if(programs[i].type==1)std::memcpy(image_+programs[i].vaddr,file_.data()+programs[i].offset,programs[i].filesz);
    unsigned dynsym_index=0;
    for(unsigned i=0;i<h.shnum;++i)if(sections[i].type==11){dynsym_index=i;break;}
    Require(dynsym_index&&sections[dynsym_index].entsize==sizeof(Symbol32),"ELF dynamic symbols unavailable");
    const Section& sy=sections[dynsym_index];Require(sy.link<h.shnum,"invalid symbol string section");const Section& st=sections[sy.link];file_range(sy.offset,sy.size);file_range(st.offset,st.size);
    symbols_=file_.data()+sy.offset;symbol_count_=sy.size/sizeof(Symbol32);strings_=reinterpret_cast<const char*>(file_.data()+st.offset);strings_size_=st.size;
    auto symbols=reinterpret_cast<const Symbol32*>(symbols_);std::vector<std::uintptr_t> resolved(symbol_count_,0);std::vector<std::string> missing;
    for(std::size_t i=1;i<symbol_count_;++i){const Symbol32& s=symbols[i];Require(s.name<strings_size_&&std::memchr(strings_+s.name,0,strings_size_-s.name),"unterminated ELF symbol");
        if(s.shndx==0){void* imported=ResolveImport(strings_+s.name);if(!imported&&(s.info>>4)!=2)missing.push_back(strings_+s.name);resolved[i]=reinterpret_cast<std::uintptr_t>(imported);}
        else if(s.shndx==0xfff1)resolved[i]=s.value;
        else{image_range(s.value,s.size);resolved[i]=reinterpret_cast<std::uintptr_t>(image_+s.value);}}
    if(!missing.empty()){std::ostringstream message;message<<"Unresolved SDK imports ("<<missing.size()<<"):";for(const auto& name:missing)message<<' '<<name;throw std::runtime_error(message.str());}
    for(unsigned i=0;i<h.shnum;++i)if(sections[i].type==9){const Section& r=sections[i];Require(r.link==dynsym_index&&r.entsize==sizeof(Relocation),"unsupported ELF relocation table");file_range(r.offset,r.size);auto entries=reinterpret_cast<const Relocation*>(file_.data()+r.offset);
        for(unsigned j=0;j<r.size/sizeof(Relocation);++j){const auto& rel=entries[j];image_range(rel.offset,4);auto target=reinterpret_cast<std::uint32_t*>(image_+rel.offset);unsigned type=rel.info&255u,index=rel.info>>8;Require(index<resolved.size(),"relocation symbol out of range");
            if(type==8)*target+=reinterpret_cast<std::uintptr_t>(image_);else if(type==1)*target+=resolved[index];else if(type==6||type==7)*target=resolved[index];else if(type)throw std::runtime_error("unsupported pinned SDK relocation");}}
    for(unsigned i=0;i<h.phnum;++i)if(programs[i].type==1){DWORD old;Require(VirtualProtect(image_+programs[i].vaddr,programs[i].memsz,Protect(programs[i].flags),&old)!=0,"SDK segment protection failed");}
    FlushInstructionCache(GetCurrentProcess(),image_,image_size_);
    HMODULE gcc=GetModuleHandleW(L"libgcc_s_dw2-1.dll");if(!gcc)gcc=LoadLibraryW((ModuleDirectory()+L"libgcc_s_dw2-1.dll").c_str());
    typedef void(*RegisterFrame)(const void*);auto register_frame=gcc?reinterpret_cast<RegisterFrame>(GetProcAddress(gcc,"__register_frame")):nullptr;Require(register_frame!=nullptr,"native DWARF unwinder not available");
    Require(h.shstrndx<h.shnum,"ELF section name table missing");const Section& sn=sections[h.shstrndx];file_range(sn.offset,sn.size);const char* names=reinterpret_cast<const char*>(file_.data()+sn.offset);
    for(unsigned i=0;i<h.shnum;++i)if(sections[i].name<sn.size&&std::strcmp(names+sections[i].name,".eh_frame")==0){image_range(sections[i].addr,sections[i].size);register_frame(image_+sections[i].addr);}
    std::uint32_t init=0,array=0,array_size=0;
    for(unsigned i=0;i<h.phnum;++i)if(programs[i].type==2){image_range(programs[i].vaddr,programs[i].memsz);auto dyn=reinterpret_cast<const Dynamic*>(image_+programs[i].vaddr);for(unsigned j=0;j<programs[i].memsz/sizeof(Dynamic)&&dyn[j].tag;++j){if(dyn[j].tag==12)init=dyn[j].value;if(dyn[j].tag==25)array=dyn[j].value;if(dyn[j].tag==27)array_size=dyn[j].value;}}
    if(init){image_range(init,1);reinterpret_cast<void(*)()>(image_+init)();}
    if(array){image_range(array,array_size);for(unsigned i=0;i<array_size/4;++i){auto f=reinterpret_cast<void(**)()>(image_+array)[i];if(f&&reinterpret_cast<std::uintptr_t>(f)!=0xffffffffu)f();}}
}
void* ElfImage::Symbol(const char* name)const{if(!image_)return nullptr;auto symbols=reinterpret_cast<const Symbol32*>(symbols_);for(std::size_t i=1;i<symbol_count_;++i)if(symbols[i].shndx&&std::strcmp(strings_+symbols[i].name,name)==0)return image_+symbols[i].value;return nullptr;}
std::size_t ElfImage::SymbolSize(const char* name)const{if(!image_)return 0;auto symbols=reinterpret_cast<const Symbol32*>(symbols_);for(std::size_t i=1;i<symbol_count_;++i)if(symbols[i].shndx&&std::strcmp(strings_+symbols[i].name,name)==0)return symbols[i].size;return 0;}
} }
