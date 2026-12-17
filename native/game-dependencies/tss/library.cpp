#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include "elf_image.hpp"
#include "glibc_random.hpp"
#include "stack.hpp"
#include <mutex>
#include <cstdio>
#include <exception>
namespace {
dnf::tss::ElfImage image;
std::once_flag once;
void* lookup(const char* name){
    dnf_tss_prepare_stack();
    try{std::call_once(once,[]{
        WSADATA winsock;if(WSAStartup(MAKEWORD(2,2),&winsock))throw std::runtime_error("Winsock startup failed");std::atexit([]{WSACleanup();});
        std::uint32_t seed;if(BCryptGenRandom(nullptr,reinterpret_cast<PUCHAR>(&seed),sizeof(seed),BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)throw std::runtime_error("SDK random seed unavailable");dnf::tss::SeedRandom(seed);
        CreateDirectoryA("log",nullptr);CreateDirectoryA("log/vendor-sdk",nullptr);CreateDirectoryA("../sec",nullptr);CreateDirectoryA("../shared",nullptr);CreateDirectoryA("../shared/tmp",nullptr);
        image.Load(dnf::tss::ModuleDirectory()+L"vendor-tss-sdk.elf");
    });return image.Symbol(name);}
    catch(const std::exception& error){std::fprintf(stderr,"Windows TSS SDK: %s\n",error.what());return nullptr;}
}
}
extern "C" __declspec(dllexport) void* GetAntiBotInterfaceAll(){auto target=reinterpret_cast<void*(*)()>(lookup("GetAntiBotInterfaceAll"));try{return target?dnf::tss::ProtectAntibotStack(image,target()):nullptr;}catch(const std::exception& error){std::fprintf(stderr,"Windows SDK virtual ABI: %s\n",error.what());return nullptr;}}
extern "C" __declspec(dllexport) void* tss_sdk_get_comm_interf(){auto target=reinterpret_cast<void*(*)()>(lookup("tss_sdk_get_comm_interf"));return target?target():nullptr;}
extern "C" __declspec(dllexport) void* tss_sdk_get_anti_interf(){auto target=reinterpret_cast<void*(*)()>(lookup("tss_sdk_get_anti_interf"));return target?target():nullptr;}
extern "C" __declspec(dllexport) void* tss_sdk_get_captcha_interf(){auto target=reinterpret_cast<void*(*)()>(lookup("tss_sdk_get_captcha_interf"));return target?target():nullptr;}
extern "C" __declspec(dllexport) void* tss_sdk_get_safemode_interf(){auto target=reinterpret_cast<void*(*)()>(lookup("tss_sdk_get_safemode_interf"));return target?target():nullptr;}
extern "C" __declspec(dllexport) void* tss_sdk_get_uic_interf(){auto target=reinterpret_cast<void*(*)()>(lookup("tss_sdk_get_uic_interf"));return target?target():nullptr;}
extern "C" __declspec(dllexport) void* dnf_tss_lookup(const char* name){return name?lookup(name):nullptr;}
extern "C" __declspec(dllexport) void dnf_tss_seed_random(std::uint32_t seed){dnf::tss::SeedRandom(seed);}
extern "C" __declspec(dllexport) const char* dnf_tss_last_detail(){
    static thread_local std::string message;message.clear();
    typedef std::string (__attribute__((__cdecl__,callee_pop_aggregate_return(1))) *Getter)(void*);
    const char* objects[]={"_ZN12tss_sdk_impl15TssSdkFramework11plugin_mgr_E","_ZN12tss_sdk_impl15TssSdkFramework9comm_svc_E"};
    const char* methods[]={"_ZN12tss_sdk_impl15TssSdkPluginMgr14get_last_errorEv","_ZN12tss_sdk_impl13TssSdkCommSvc14get_last_errorEv"};
    for(unsigned i=0;i<2;++i){auto object=static_cast<void**>(lookup(objects[i]));auto method=reinterpret_cast<Getter>(lookup(methods[i]));if(object&&*object&&method){std::string detail=method(*object);if(!detail.empty()){if(!message.empty())message+='\n';message+=detail;}}}return message.c_str();
}
