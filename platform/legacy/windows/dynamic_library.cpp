#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#include <dlfcn.h>
#include <string>
#include <vector>
#include <cstring>
namespace {
thread_local std::string last_error,module_name;
thread_local bool error_pending=false;
void error(const char* operation){DWORD code=GetLastError();char text[2048]={};FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM|FORMAT_MESSAGE_IGNORE_INSERTS,nullptr,code,0,text,sizeof(text),nullptr);last_error=std::string(operation)+": "+text;error_pending=true;}
std::vector<HMODULE> modules(){std::vector<HMODULE> list(256);DWORD bytes=0;for(;;){if(!EnumProcessModules(GetCurrentProcess(),list.data(),static_cast<DWORD>(list.size()*sizeof(HMODULE)),&bytes))return {};if(bytes<=list.size()*sizeof(HMODULE)){list.resize(bytes/sizeof(HMODULE));return list;}list.resize(bytes/sizeof(HMODULE)+16);}}
}
extern "C" void* dlopen(const char* name,int mode){
    if(mode&~(RTLD_LAZY|RTLD_NOW|RTLD_NOLOAD|RTLD_GLOBAL|RTLD_NODELETE)){SetLastError(ERROR_NOT_SUPPORTED);error("dlopen mode");return nullptr;}
    HMODULE module=nullptr;if(!name)module=GetModuleHandleW(nullptr);else if(mode&RTLD_NOLOAD)GetModuleHandleExA(0,name,&module);else module=LoadLibraryA(name);
    if(!module){error(name?name:"current executable");return nullptr;}
    if(mode&RTLD_NODELETE){HMODULE pinned=nullptr;if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_PIN,reinterpret_cast<LPCSTR>(module),&pinned)){if(name)FreeLibrary(module);error("dlopen pin");return nullptr;}}
    return module;
}
extern "C" void* dlsym(void* handle,const char* name){
    if(!name){SetLastError(ERROR_INVALID_PARAMETER);error("dlsym");return nullptr;}
    if(handle!=RTLD_DEFAULT&&handle!=RTLD_NEXT){auto function=GetProcAddress(static_cast<HMODULE>(handle),name);if(!function)error(name);return reinterpret_cast<void*>(function);}
    HMODULE caller=nullptr;if(handle==RTLD_NEXT)GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCSTR>(__builtin_return_address(0)),&caller);
    bool search=handle==RTLD_DEFAULT;for(auto module:modules()){if(!search){if(module==caller)search=true;continue;}if(auto function=GetProcAddress(module,name))return reinterpret_cast<void*>(function);}
    SetLastError(ERROR_PROC_NOT_FOUND);error(name);return nullptr;
}
extern "C" int dlclose(void* handle){if(!handle){SetLastError(ERROR_INVALID_HANDLE);error("dlclose");return -1;}if(handle==GetModuleHandleW(nullptr))return 0;if(!FreeLibrary(static_cast<HMODULE>(handle))){error("dlclose");return -1;}return 0;}
extern "C" char* dlerror(){if(!error_pending)return nullptr;error_pending=false;return const_cast<char*>(last_error.c_str());}
extern "C" int dladdr(const void* address,Dl_info* output){
    if(!output)return 0;HMODULE module=nullptr;if(!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCSTR>(address),&module))return 0;
    std::vector<char> name(32768);DWORD length=GetModuleFileNameA(module,name.data(),static_cast<DWORD>(name.size()));if(!length||length>=name.size())return 0;module_name.assign(name.data(),length);std::memset(output,0,sizeof(*output));output->dli_fname=module_name.c_str();output->dli_fbase=module;return 1;
}
