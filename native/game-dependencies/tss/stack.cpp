#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <vector>
#include <mutex>
#include <stdexcept>
#include "elf_image.hpp"
#include "stack.hpp"
namespace {
static thread_local std::uintptr_t prepared_floor=~std::uintptr_t(0);
__attribute__((noinline)) std::uintptr_t commit_stack(std::size_t bytes){
    // MinGW emits ___chkstk_ms for the dynamic alloca. It touches every guard
    // page; the retained Linux code's large stack frames have no such probes.
    volatile unsigned char* memory=static_cast<volatile unsigned char*>(__builtin_alloca(bytes));
    for(std::size_t i=0;i<bytes;i+=4096)memory[i]=0;
    if(bytes)memory[bytes-1]=0;return reinterpret_cast<std::uintptr_t>(memory);
}
}
extern "C" void dnf_tss_prepare_stack() noexcept{
    unsigned char marker;auto current=reinterpret_cast<std::uintptr_t>(&marker);
    if(prepared_floor<current&&current-prepared_floor>=512*1024)return;
    MEMORY_BASIC_INFORMATION memory{};if(!VirtualQuery(&marker,&memory,sizeof(memory)))std::abort();
    auto base=reinterpret_cast<std::uintptr_t>(memory.AllocationBase);if(current<=base+65536)std::abort();
    std::size_t bytes=(std::min)(std::size_t(1024*1024),std::size_t(current-base-65536));
    prepared_floor=commit_stack(bytes);
}
extern "C" {void* dnf_tss_targets[64]={};}
#define DNF_TSS_ENTRY(n) extern "C" void dnf_tss_entry_##n();
#include "stack_entries.inc"
#undef DNF_TSS_ENTRY
namespace dnf { namespace tss {
void* ProtectAntibotStack(ElfImage& image,void* object){
    if(!object)return nullptr;static std::mutex gate;static void* original_object=nullptr;static std::vector<void*> table;
    std::lock_guard<std::mutex> lock(gate);if(original_object==object)return object;
    if(original_object)throw std::runtime_error("unexpected second Antibot singleton");
    std::size_t bytes=image.SymbolSize("_ZTV16AntibotInterface");if(bytes<18*sizeof(void*)||bytes>66*sizeof(void*)||bytes%sizeof(void*))throw std::runtime_error("vendor virtual table size differs");
    std::size_t count=bytes/sizeof(void*)-2;void** source=*static_cast<void***>(object);table.resize(count+2);table[0]=source[-2];table[1]=source[-1];
    void* entries[]={
#define DNF_TSS_ENTRY(n) reinterpret_cast<void*>(&dnf_tss_entry_##n),
#include "stack_entries.inc"
#undef DNF_TSS_ENTRY
    };
    for(std::size_t i=0;i<count;++i){dnf_tss_targets[i]=source[i];table[i+2]=entries[i];}
    *static_cast<void***>(object)=table.data()+2;original_object=object;return object;
}
} }
