#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysinfo.h>
#include <sys/shm.h>
#include <sys/mman.h>
#include <sys/sem.h>
#include <sys/file.h>
#include <unistd.h>
#include <algorithm>
#include <vector>
#include <mutex>
#include <memory>
#include <string>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <ctime>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include "glibc_abi.hpp"
#include "calendar.hpp"
#include "linux_errno.hpp"
extern "C" int open(const char*,int,...);
extern "C" int close(int);
extern "C" int fcntl(int,int,...);
extern "C" void* dnf_mmap64(void*,std::size_t,int,int,int,std::int64_t);
namespace dnf { namespace tss {
std::string TranslatePath(const char* value){
    std::string path=value?value:"";while(path.compare(0,2,"./")==0)path.erase(0,2);
    if(path=="/tmp"||path=="/tmp/")return "../shared/tmp";
    if(path.compare(0,13,"/tmp/tss_sdk_")==0)return "./log/vendor-sdk/"+path.substr(5);
    if(path.compare(0,5,"/tmp/")==0)return "../shared/tmp/"+path.substr(5);
    if(path=="sec")return "../sec";
    if(path.compare(0,4,"sec/")==0)return "../sec/"+path.substr(4);
    const char* roles[]={"gunnersvr","secagent","zergsvr"};
    for(auto role:roles){std::string prefix=std::string("/home/neople/secsvr/")+role+"/";if(path.compare(0,prefix.size(),prefix)==0)return std::string("../df_")+role+"_r/"+path.substr(prefix.size());}
    return path;
}
namespace {
struct FileInfo{BY_HANDLE_FILE_INFORMATION identity;std::uint64_t size,allocation;};
bool information(HANDLE file,FileInfo& info){
    if(!GetFileInformationByHandle(file,&info.identity))return false;
    info.size=(std::uint64_t(info.identity.nFileSizeHigh)<<32)|info.identity.nFileSizeLow;
    FILE_STANDARD_INFO standard{};info.allocation=GetFileInformationByHandleEx(file,FileStandardInfo,&standard,sizeof(standard))?static_cast<std::uint64_t>(standard.AllocationSize.QuadPart):((info.size+4095)/4096)*4096;return true;
}
GlibcTimespec filetime(FILETIME value){std::uint64_t t=(std::uint64_t(value.dwHighDateTime)<<32)|value.dwLowDateTime;if(t<116444736000000000ull)return {0,0};t-=116444736000000000ull;return {static_cast<std::int32_t>(t/10000000ull),static_cast<std::int32_t>((t%10000000ull)*100ull)};}
template<class Stat>void fill_stat(const FileInfo& input,Stat& out){
    std::memset(&out,0,sizeof(out));out.dev=input.identity.dwVolumeSerialNumber;out.ino=(std::uint64_t(input.identity.nFileIndexHigh)<<32)|input.identity.nFileIndexLow;
    out.mode=(input.identity.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)?0040000|0777:0100000|0666;if(input.identity.dwFileAttributes&FILE_ATTRIBUTE_READONLY)out.mode&=~0222;
    out.nlink=input.identity.nNumberOfLinks;out.size=input.size;out.blksize=4096;out.blocks=(input.allocation+511)/512;out.atime=filetime(input.identity.ftLastAccessTime);out.mtime=filetime(input.identity.ftLastWriteTime);out.ctime=filetime(input.identity.ftCreationTime);
}
template<class Stat>int stat_path(const char* path,Stat* out){
    if(!path||!out){errno=EFAULT;return -1;}
    if(std::strncmp(path,"/dev/shm/",9)==0){int fd=::shm_open(path+9,0,0);if(fd<0)return -1;FileInfo data{};bool ok=information(reinterpret_cast<HANDLE>(_get_osfhandle(fd)),data);::close(fd);if(!ok){errno=EIO;return -1;}fill_stat(data,*out);return 0;}
    std::string local=TranslatePath(path);HANDLE handle=CreateFileA(local.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);
    if(handle==INVALID_HANDLE_VALUE){DWORD error=GetLastError();errno=error==ERROR_FILE_NOT_FOUND||error==ERROR_PATH_NOT_FOUND?ENOENT:EACCES;return -1;}FileInfo data{};bool ok=information(handle,data);CloseHandle(handle);if(!ok){errno=EIO;return -1;}fill_stat(data,*out);return 0;
}
int xstat32(int version,const char* path,GlibcStat32* out){if(version!=3&&version!=1){errno=EINVAL;return -1;}return stat_path(path,out);}
int xstat64(int version,const char* path,GlibcStat64* out){if(version!=3&&version!=1){errno=EINVAL;return -1;}int result=stat_path(path,out);if(!result)out->old_ino=static_cast<std::uint32_t>(out->ino);return result;}
int fxstat64(int version,int fd,GlibcStat64* out){if(!out||(version!=3&&version!=1)){errno=EINVAL;return -1;}FileInfo data{};if(!information(reinterpret_cast<HANDLE>(_get_osfhandle(fd)),data)){errno=EBADF;return -1;}fill_stat(data,*out);out->old_ino=static_cast<std::uint32_t>(out->ino);return 0;}
int open64(const char* path,int flags,...){if(flags&~(3|0x40|0x80|0x100|0x200|0x400|0x800|0x8000|0x80000)){errno=ENOTSUP;return -1;}return ::open(TranslatePath(path).c_str(),flags,0666);}
FILE* fopen_binary(const char* path,const char* mode){std::string binary=mode?mode:"";if(binary.find('b')==std::string::npos)binary+='b';binary.erase(std::remove(binary.begin(),binary.end(),'e'),binary.end());return std::fopen(TranslatePath(path).c_str(),binary.c_str());}
int access_path(const char* path,int mode){return ::_access(TranslatePath(path).c_str(),mode&6);}
int mkdir_path(const char* path,unsigned){auto local=TranslatePath(path);if(CreateDirectoryA(local.c_str(),nullptr))return 0;DWORD error=GetLastError();if(GetFileAttributesA(local.c_str())!=INVALID_FILE_ATTRIBUTES)errno=EEXIST;else errno=error==ERROR_ALREADY_EXISTS?EEXIST:(error==ERROR_PATH_NOT_FOUND?ENOENT:EACCES);return -1;}
int unlink_path(const char* path){if(DeleteFileA(TranslatePath(path).c_str()))return 0;errno=GetLastError()==ERROR_FILE_NOT_FOUND?ENOENT:EACCES;return -1;}
int rmdir_path(const char* path){if(RemoveDirectoryA(TranslatePath(path).c_str()))return 0;errno=GetLastError()==ERROR_DIR_NOT_EMPTY?ENOTEMPTY:ENOENT;return -1;}
int rename_path(const char* from,const char* to){if(MoveFileExA(TranslatePath(from).c_str(),TranslatePath(to).c_str(),MOVEFILE_REPLACE_EXISTING))return 0;errno=GetLastError()==ERROR_FILE_NOT_FOUND?ENOENT:EACCES;return -1;}
int truncate_fd(int fd,std::int64_t size){if(size<0){errno=EINVAL;return -1;}int result=::_chsize_s(fd,size);if(result){errno=result;return -1;}return 0;}
int truncate_path(const char* path,std::int64_t size){int fd=open64(path,2);if(fd<0)return -1;int result=truncate_fd(fd,size);int error=errno;::close(fd);errno=error;return result;}
std::int64_t seek64(int fd,std::int64_t offset,int origin){return ::_lseeki64(fd,offset,origin);}
int temporary(char* pattern){std::size_t length=pattern?std::strlen(pattern):0;if(length<6||std::strcmp(pattern+length-6,"XXXXXX")){errno=EINVAL;return -1;}char original[7]="XXXXXX";for(unsigned attempt=0;attempt<100;++attempt){unsigned seed=GetTickCount()^GetCurrentProcessId()^(attempt*0x9e3779b9u);for(unsigned i=0;i<6;++i){seed=seed*1664525u+1013904223u;pattern[length-6+i]="abcdefghijklmnopqrstuvwxyz0123456789"[seed%36];}int fd=open64(pattern,2|0x40|0x80);if(fd>=0||errno!=EEXIST)return fd;}std::memcpy(pattern+length-6,original,7);errno=EEXIST;return -1;}
struct Directory{HANDLE search;WIN32_FIND_DATAA data;bool first;unsigned dots;std::int64_t position;std::string path;GlibcDirent64 result;std::mutex gate;};
void* directory_open(const char* path){std::unique_ptr<Directory> d(new Directory);d->path=TranslatePath(path);DWORD attributes=GetFileAttributesA(d->path.c_str());if(attributes==INVALID_FILE_ATTRIBUTES){errno=ENOENT;return nullptr;}if(!(attributes&FILE_ATTRIBUTE_DIRECTORY)){errno=ENOTDIR;return nullptr;}d->search=FindFirstFileA((d->path+"/*").c_str(),&d->data);d->first=true;d->dots=0;d->position=0;return d.release();}
GlibcDirent64* directory_read_unlocked(Directory* d){
    std::memset(&d->result,0,sizeof(d->result));std::string name;DWORD attributes=FILE_ATTRIBUTE_DIRECTORY;
    if(d->dots<2)name=d->dots++?"..":".";
    else{if(d->search==INVALID_HANDLE_VALUE)return nullptr;for(;;){if(!d->first&&!FindNextFileA(d->search,&d->data))return nullptr;d->first=false;name=d->data.cFileName;if(name!="."&&name!="..")break;}attributes=d->data.dwFileAttributes;}
    if(name.size()>=sizeof(d->result.name)){errno=ENAMETOOLONG;return nullptr;}std::memcpy(d->result.name,name.c_str(),name.size()+1);d->result.reclen=static_cast<std::uint16_t>((19+name.size()+1+3)&~3u);d->result.offset=++d->position;d->result.type=(attributes&FILE_ATTRIBUTE_DIRECTORY)?4:8;
    HANDLE h=CreateFileA((d->path+"/"+name).c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);if(h!=INVALID_HANDLE_VALUE){BY_HANDLE_FILE_INFORMATION info;if(GetFileInformationByHandle(h,&info))d->result.ino=(std::uint64_t(info.nFileIndexHigh)<<32)|info.nFileIndexLow;CloseHandle(h);}return &d->result;
}
GlibcDirent64* directory_read(void* value){if(!value){errno=EBADF;return nullptr;}auto d=static_cast<Directory*>(value);std::lock_guard<std::mutex> lock(d->gate);return directory_read_unlocked(d);}
int directory_read_r(void* value,GlibcDirent64* output,GlibcDirent64** result){if(!value||!output||!result)return EINVAL;auto d=static_cast<Directory*>(value);std::lock_guard<std::mutex> lock(d->gate);errno=0;auto found=directory_read_unlocked(d);if(found){*output=*found;*result=output;return 0;}*result=nullptr;return errno;}
int directory_close(void* value){if(!value){errno=EBADF;return -1;}std::unique_ptr<Directory> d(static_cast<Directory*>(value));if(d->search!=INVALID_HANDLE_VALUE)FindClose(d->search);return 0;}
int directory_sort(const GlibcDirent64** left,const GlibcDirent64** right){return std::strcoll((*left)->name,(*right)->name);}
int directory_scan(const char* path,GlibcDirent64*** output,int(*filter)(const GlibcDirent64*),int(*compare)(const GlibcDirent64**,const GlibcDirent64**)){
    if(!output){errno=EINVAL;return -1;}auto d=directory_open(path);if(!d)return -1;std::vector<GlibcDirent64*> entries;errno=0;
    while(auto item=directory_read(d))if(!filter||filter(item)){auto copy=static_cast<GlibcDirent64*>(std::malloc(sizeof(*item)));if(!copy){for(auto p:entries)std::free(p);directory_close(d);errno=ENOMEM;return -1;}*copy=*item;entries.push_back(copy);}
    int error=errno;directory_close(d);if(error){for(auto p:entries)std::free(p);errno=error;return -1;}auto list=static_cast<GlibcDirent64**>(std::malloc(entries.size()*sizeof(GlibcDirent64*)));if(!list&&!entries.empty()){for(auto p:entries)std::free(p);errno=ENOMEM;return -1;}std::copy(entries.begin(),entries.end(),list);if(compare)std::qsort(list,entries.size(),sizeof(*list),reinterpret_cast<int(*)(const void*,const void*)>(compare));*output=list;return static_cast<int>(entries.size());
}
std::int32_t now32(std::int32_t* output){auto t=::_time32(nullptr);if(output)*output=t;return t;}
GlibcTm* local32(const std::int32_t* input,GlibcTm* output){if(!input||!output){errno=EINVAL;return nullptr;}tm value;__time32_t seconds=*input;if(::_localtime32_s(&value,&seconds))return nullptr;std::memcpy(output,&value,sizeof(tm));long zone=::_timezone,bias=::_dstbias;output->gmtoff=-zone-(value.tm_isdst>0?bias:0);output->zone=::_tzname[value.tm_isdst>0?1:0];return output;}
GlibcTm* gm32(const std::int32_t* input,GlibcTm* output){if(!input||!output){errno=EINVAL;return nullptr;}tm value;__time32_t seconds=*input;if(::_gmtime32_s(&value,&seconds))return nullptr;std::memcpy(output,&value,sizeof(tm));output->gmtoff=0;output->zone="UTC";return output;}
GlibcTm* local_static(const std::int32_t* input){static thread_local GlibcTm output;return local32(input,&output);}
std::int32_t mktime32(GlibcTm* value){return ::_mktime32(reinterpret_cast<tm*>(value));}
long sysconf_value(int name){SYSTEM_INFO info;GetSystemInfo(&info);switch(name){case 2:return 100;case 4:return 65536;case 5:return ::_getmaxstdio();case 30:return info.dwPageSize;case 83:case 84:return info.dwNumberOfProcessors;default:errno=EINVAL;return -1;}}
int parent_pid(){HANDLE snapshot=CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS,0);if(snapshot==INVALID_HANDLE_VALUE){errno=EIO;return -1;}PROCESSENTRY32 entry{};entry.dwSize=sizeof(entry);int result=0;if(Process32First(snapshot,&entry))do{if(entry.th32ProcessID==GetCurrentProcessId()){result=entry.th32ParentProcessID;break;}}while(Process32Next(snapshot,&entry));CloseHandle(snapshot);return result;}
long syscall_value(long number,...){if(number==224)return GetCurrentThreadId();if(number==20)return GetCurrentProcessId();if(number==64)return parent_pid();errno=ENOSYS;return -1;}
unsigned sleep_seconds(unsigned seconds){std::uint64_t remaining=static_cast<std::uint64_t>(seconds)*1000;while(remaining){DWORD block=static_cast<DWORD>((std::min)(remaining,static_cast<std::uint64_t>(0xfffffffeu)));Sleep(block);remaining-=block;}return 0;}
int sleep_microseconds(unsigned microseconds){Sleep((microseconds+999ull)/1000ull);return 0;}
char* parse_time(const char* text,const char* format,GlibcTm* output){
    return ParseCalendarTime(text,format,output);
}
struct Pagefiles{std::uint64_t total,used;};
BOOL CALLBACK pagefile_information(void* context,PENUM_PAGE_FILE_INFORMATION info,LPCSTR){auto values=static_cast<Pagefiles*>(context);values->total+=info->TotalSize;values->used+=info->TotalInUse;return TRUE;}
int system_information(struct sysinfo* output){
    if(!output){errno=EFAULT;return -1;}MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);if(!GlobalMemoryStatusEx(&memory)){errno=EIO;return -1;}SYSTEM_INFO hardware;GetSystemInfo(&hardware);
    std::memset(output,0,sizeof(*output));output->uptime=static_cast<long>(GetTickCount64()/1000);output->mem_unit=hardware.dwPageSize;output->totalram=static_cast<unsigned long>(memory.ullTotalPhys/output->mem_unit);output->freeram=static_cast<unsigned long>(memory.ullAvailPhys/output->mem_unit);
    Pagefiles files{};if(!EnumPageFilesA(pagefile_information,&files)){errno=EIO;return -1;}output->totalswap=static_cast<unsigned long>((std::min)(files.total,static_cast<std::uint64_t>(ULONG_MAX)));output->freeswap=static_cast<unsigned long>((std::min)(files.total-files.used,static_cast<std::uint64_t>(ULONG_MAX)));
    std::vector<DWORD> processes(4096);DWORD bytes=0;while(EnumProcesses(processes.data(),static_cast<DWORD>(processes.size()*sizeof(DWORD)),&bytes)&&bytes==processes.size()*sizeof(DWORD))processes.resize(processes.size()*2);output->procs=static_cast<unsigned short>((std::min)(static_cast<std::size_t>(bytes/sizeof(DWORD)),static_cast<std::size_t>(65535)));
    // Windows has no Unix run-queue load counter. Report a measured EWMA of
    // busy CPU cores at the same fixed-point scale; memory/process counts are
    // native counters. IRQ and buffer accounting stay in Windows kernel/cache.
    FILETIME idle,kernel,user;if(!GetSystemTimes(&idle,&kernel,&user)){errno=EIO;return -1;}
    auto ticks=[](FILETIME value){return (std::uint64_t(value.dwHighDateTime)<<32)|value.dwLowDateTime;};
    static std::mutex gate;static std::uint64_t previous_total=0,previous_idle=0,previous_ms=0;static double averages[3]={};
    std::lock_guard<std::mutex> guard(gate);auto total=ticks(kernel)+ticks(user),idle_ticks=ticks(idle),now=GetTickCount64();
    double busy=total>previous_total?static_cast<double>((total-previous_total)-(idle_ticks-previous_idle))/(total-previous_total)*hardware.dwNumberOfProcessors:0;
    double seconds=previous_ms?static_cast<double>(now-previous_ms)/1000:1;const double windows[]={60,300,900};for(unsigned i=0;i<3;++i){double weight=std::exp(-seconds/windows[i]);averages[i]=previous_ms?averages[i]*weight+busy*(1-weight):busy;output->loads[i]=static_cast<unsigned long>(averages[i]*65536);}
    previous_total=total;previous_idle=idle_ticks;previous_ms=now;return 0;
}
}
void* ResolveFileImport(const char* name){
#define MAP(symbol,target) if(std::strcmp(name,symbol)==0)return reinterpret_cast<void*>(&target)
    MAP("__xstat",xstat32);MAP("__xstat64",xstat64);MAP("__fxstat64",fxstat64);MAP("open64",open64);
    MAP("fopen",fopen_binary);MAP("fopen64",fopen_binary);MAP("access",access_path);MAP("mkdir",mkdir_path);MAP("rmdir",rmdir_path);MAP("unlink",unlink_path);MAP("remove",unlink_path);MAP("rename",rename_path);
    MAP("ftruncate64",truncate_fd);MAP("truncate64",truncate_path);MAP("lseek64",seek64);MAP("mkstemp",temporary);MAP("mkstemp64",temporary);
    MAP("opendir",directory_open);MAP("readdir64",directory_read);MAP("readdir64_r",directory_read_r);MAP("closedir",directory_close);MAP("scandir64",directory_scan);MAP("alphasort64",directory_sort);
    MAP("time",now32);MAP("localtime",local_static);MAP("localtime_r",local32);MAP("gmtime_r",gm32);MAP("mktime",mktime32);MAP("sysconf",sysconf_value);MAP("syscall",syscall_value);MAP("getppid",parent_pid);MAP("sleep",sleep_seconds);MAP("usleep",sleep_microseconds);
    MAP("strptime",parse_time);MAP("sysinfo",system_information);
    MAP("mmap64",dnf_mmap64);MAP("munmap",::munmap);MAP("mprotect",::mprotect);MAP("msync",::msync);MAP("shm_open",::shm_open);MAP("shm_unlink",::shm_unlink);MAP("shmget",::shmget);MAP("shmat",::shmat);MAP("shmdt",::shmdt);MAP("shmctl",::shmctl);MAP("semget",::semget);MAP("semop",::semop);MAP("semctl",::semctl);MAP("flock",::flock);
#undef MAP
    return nullptr;
}
} }
