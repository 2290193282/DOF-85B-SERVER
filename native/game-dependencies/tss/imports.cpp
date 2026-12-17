#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <bits/stdc++.h>
#include <windows.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/time.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#include <iconv.h>
#include "signal_api.hpp"
#include "elf_image.hpp"
#include "glibc_abi.hpp"
#include "glibc_random.hpp"
#include "linux_errno.hpp"
extern "C" int dnf_posix_close(int);
extern "C" int dnf_posix_read(int,void*,unsigned);
extern "C" int dnf_posix_write(int,const void*,unsigned);
extern "C" int fcntl(int,int,...);
extern "C" pid_t fork();
extern "C" pid_t setsid();
namespace dnf { namespace tss {
namespace {
std::mutex random_gate;
Random random_state;
int random_value(){std::lock_guard<std::mutex> guard(random_gate);return random_state.next();}
int* errno_address(){return &errno;}
long strtol_internal(const char* text,char** end,int base,int){return std::strtol(text,end,base);}
unsigned long strtoul_internal(const char* text,char** end,int base,int){return std::strtoul(text,end,base);}
long long strtoll_internal(const char* text,char** end,int base,int){return std::strtoll(text,end,base);}
unsigned long long strtoull_internal(const char* text,char** end,int base,int){return std::strtoull(text,end,base);}
double strtod_internal(const char* text,char** end,int){return std::strtod(text,end);}
typedef void(*SignalHandler)(int);
SignalHandler signal_value(int signal,SignalHandler handler){struct sigaction action{},previous{};action.sa_handler=handler;if(::sigaction(signal,&action,&previous))return SIG_ERR;return previous.sa_handler;}
int pid_value(){return GetCurrentProcessId();}
int gettimeofday_value(timeval* time,void* zone){return ::gettimeofday(time,static_cast<struct timezone*>(zone));}
int clock_value(int clock,timespec* value){return ::clock_gettime(clock,value);}
int io_getc(FILE* stream){return std::fgetc(stream);}
int io_putc(int character,FILE* stream){return std::fputc(character,stream);}
int string_casecmp(const char* left,const char* right){return ::_stricmp(left,right);}
int string_ncasecmp(const char* left,const char* right,std::size_t length){return ::_strnicmp(left,right,length);}
char* string_token(char* text,const char* separators,char** saved){return ::strtok_r(text,separators,saved);}
unsigned long long divide_unsigned(unsigned long long left,unsigned long long right){return left/right;}
unsigned long long modulo_unsigned(unsigned long long left,unsigned long long right){return left%right;}
long long divide_signed(long long left,long long right){return left/right;}
long long modulo_signed(long long left,long long right){return left%right;}
struct ExitRecord{void(*function)(void*);void* object;void* dso;};
struct ExitQueue{std::mutex gate;std::vector<ExitRecord> records;};
ExitQueue& exit_queue(){static ExitQueue queue;return queue;}
void finalize(void* dso){for(;;){ExitRecord record{};{auto& queue=exit_queue();std::lock_guard<std::mutex> guard(queue.gate);for(auto it=queue.records.rbegin();it!=queue.records.rend();++it)if(it->function&&(!dso||it->dso==dso)){record=*it;it->function=nullptr;break;}}if(!record.function)return;record.function(record.object);}}
void finalize_all(){finalize(nullptr);}
int register_exit(void(*function)(void*),void* object,void* dso){static const bool registered=[](){exit_queue();return std::atexit(finalize_all)==0;}();if(!registered)return -1;auto& queue=exit_queue();std::lock_guard<std::mutex> guard(queue.gate);queue.records.push_back({function,object,dso});return 0;}
HMODULE module(const wchar_t* name){HMODULE result=GetModuleHandleW(name);if(!result)result=LoadLibraryW((ModuleDirectory()+name).c_str());return result;}
}
void SeedRandom(std::uint32_t value){std::lock_guard<std::mutex> guard(random_gate);random_state.seed(value);}
void* ResolveImport(const char* name){
    if(void* file=ResolveFileImport(name))return file;
    if(void* thread=ResolveThreadImport(name))return thread;
    if(void* network=ResolveNetworkImport(name))return network;
#define MAP(symbol,target) if(std::strcmp(name,symbol)==0)return reinterpret_cast<void*>(&target)
    MAP("__errno_location",errno_address);MAP("__strtol_internal",strtol_internal);MAP("__strtoul_internal",strtoul_internal);MAP("__strtoll_internal",strtoll_internal);MAP("__strtoull_internal",strtoull_internal);MAP("__strtod_internal",strtod_internal);
    MAP("__cxa_atexit",register_exit);MAP("__cxa_finalize",finalize);MAP("__udivdi3",divide_unsigned);MAP("__divdi3",divide_signed);MAP("__umoddi3",modulo_unsigned);MAP("__moddi3",modulo_signed);
    MAP("signal",signal_value);MAP("getpid",pid_value);MAP("gettimeofday",gettimeofday_value);MAP("clock_gettime",clock_value);MAP("read",dnf_posix_read);MAP("write",dnf_posix_write);MAP("close",dnf_posix_close);MAP("fcntl",::fcntl);MAP("fork",::fork);MAP("setsid",::setsid);MAP("kill",::kill);
    MAP("iconv_open",::iconv_open);MAP("iconv",::iconv);MAP("iconv_close",::iconv_close);MAP("_IO_getc",io_getc);MAP("_IO_putc",io_putc);
    MAP("strcasecmp",string_casecmp);MAP("strncasecmp",string_ncasecmp);MAP("strtok_r",string_token);
    MAP("printf",std::printf);MAP("fprintf",std::fprintf);MAP("vfprintf",std::vfprintf);MAP("snprintf",std::snprintf);MAP("vsnprintf",std::vsnprintf);MAP("sprintf",std::sprintf);MAP("sscanf",std::sscanf);MAP("fscanf",std::fscanf);
    MAP("rand",random_value);
#undef MAP
    if(std::strcmp(name,"stderr")==0){static FILE* error=stderr;return &error;}
    if(std::strcmp(name,"chdir")==0)return reinterpret_cast<void*>(&::_chdir);
    if(std::strcmp(name,"getcwd")==0)return reinterpret_cast<void*>(&::_getcwd);
    if(std::strcmp(name,"umask")==0)return reinterpret_cast<void*>(&::_umask);
    if(std::strncmp(name,"_Z",2)==0||std::strncmp(name,"__cxa_",6)==0||std::strcmp(name,"__gxx_personality_v0")==0){auto runtime=module(L"libstdc++-6.dll");if(runtime)if(auto address=GetProcAddress(runtime,name))return reinterpret_cast<void*>(address);}
    if(std::strncmp(name,"_Unwind_",8)==0){auto runtime=module(L"libgcc_s_dw2-1.dll");return runtime?reinterpret_cast<void*>(GetProcAddress(runtime,name)):nullptr;}
    if(std::strncmp(name,"pthread_",8)==0){auto runtime=module(L"libwinpthread-1.dll");return runtime?reinterpret_cast<void*>(GetProcAddress(runtime,name)):nullptr;}
    if(std::strcmp(name,"regcomp")==0||std::strcmp(name,"regexec")==0||std::strcmp(name,"regfree")==0||std::strcmp(name,"regerror")==0){auto regex=module(L"libgnurx-0.dll");return regex?reinterpret_cast<void*>(GetProcAddress(regex,name)):nullptr;}
    // The remaining imports are plain cdecl CRT functions with matching scalar
    // and opaque FILE* boundaries. OS-specific layouts are handled above.
    static const char* const plain[]={"malloc","free","abort","exit","atexit","memcpy","memmove","memset","memcmp","strchr","strrchr","strstr","strpbrk","strncat","strcat","strcmp","strncmp","strncpy","strlen","strcpy","strtok","strerror","qsort","isspace","isalnum","islower","tolower","toupper","getenv","system","umask","chdir","getcwd","puts","feof","fread","fwrite","fseek","ftell","fgets","fclose","strftime"};
    for(auto allowed:plain)if(std::strcmp(name,allowed)==0){HMODULE crt=GetModuleHandleW(L"msvcrt.dll");return crt?reinterpret_cast<void*>(GetProcAddress(crt,name)):nullptr;}
    return nullptr;
}
} }
