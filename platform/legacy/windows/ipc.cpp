#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define BOOST_USE_WINDOWS_H 1
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/mman.h>
#include <sys/shm.h>
#include <sys/file.h>
#include <sys/sem.h>
#include <boost/interprocess/shared_memory_object.hpp>
#include <boost/interprocess/mapped_region.hpp>
#include <boost/interprocess/exceptions.hpp>
#include <cstring>
#include <string>
#include <map>
#include <memory>
#include <mutex>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <cerrno>
#include <cstdint>
#include <cstdarg>
#include "linux_errno.hpp"

namespace {
namespace bip=boost::interprocess;
std::string ipc_prefix(){
    static std::string prefix=[](){
        char selected[96];DWORD n=GetEnvironmentVariableA("DNF_IPC_NAMESPACE",selected,sizeof(selected));
        std::wstring path;
        if(n&&n<sizeof(selected))for(unsigned i=0;i<n;++i)path+=static_cast<unsigned char>(selected[i]);
        else{wchar_t current[32768];DWORD size=GetCurrentDirectoryW(32768,current);if(!size||size>=32768)throw std::runtime_error("IPC working directory unavailable");path.assign(current,size);auto slash=path.find_last_of(L"\\/");if(slash!=std::wstring::npos)path.resize(slash);}
        std::uint64_t hash=1469598103934665603ull;for(wchar_t c:path){if(c==L'/')c=L'\\';if(c>=L'A'&&c<=L'Z')c+=32;hash^=static_cast<unsigned short>(c);hash*=1099511628211ull;}
        char text[40];std::snprintf(text,sizeof(text),"dnf-ipc-%016llx-",static_cast<unsigned long long>(hash));return std::string(text);
    }();return prefix;
}
std::string keyed(const char* kind,int id){return ipc_prefix()+kind+std::to_string(id);}
std::string posix_name(const char* path){std::uint64_t hash=1469598103934665603ull;for(const unsigned char* p=reinterpret_cast<const unsigned char*>(path);*p;++p){hash^=*p;hash*=1099511628211ull;}char text[32];std::snprintf(text,sizeof(text),"posix-%016llx",static_cast<unsigned long long>(hash));return ipc_prefix()+text;}
struct NamedLock{
    HANDLE handle;
    explicit NamedLock(const std::string& name):handle(CreateMutexA(nullptr,FALSE,("Local\\"+name).c_str())){if(!handle)throw std::runtime_error("IPC mutex creation failed");DWORD r=WaitForSingleObject(handle,INFINITE);if(r!=WAIT_OBJECT_0&&r!=WAIT_ABANDONED){CloseHandle(handle);throw std::runtime_error("IPC mutex wait failed");}}
    ~NamedLock(){ReleaseMutex(handle);CloseHandle(handle);}
};
struct Object {
    bip::shared_memory_object object;
    bip::mapped_region region;
    Object(const std::string& name,std::size_t size,bool create){
        if(create)object=bip::shared_memory_object(bip::open_or_create,name.c_str(),bip::read_write);
        else object=bip::shared_memory_object(bip::open_only,name.c_str(),bip::read_write);
        if(create){bip::offset_t previous=0;object.get_size(previous);if(!previous)object.truncate(size);else if(previous<static_cast<bip::offset_t>(size))throw std::runtime_error("IPC object size differs");}
        region=bip::mapped_region(object,bip::read_write);
    }
    void* address(){return region.get_address();}
};
int ipc_error(const bip::interprocess_exception& error){
    auto code=error.get_error_code();errno=code==bip::not_found_error?ENOENT:(code==bip::already_exists_error?EEXIST:(code==bip::out_of_memory_error?ENOMEM:EIO));
    if(errno==EIO)std::fprintf(stderr,"Windows IPC failure: %s (native=%d category=%d)\n",error.what(),error.get_native_error(),static_cast<int>(code));
    return -1;
}
int next_id(){NamedLock lock(ipc_prefix()+"id-lock");Object counter(ipc_prefix()+"id-counter",16,true);auto p=static_cast<std::uint32_t*>(counter.address());if(*p>=0x7ffffffeu){errno=ENOSPC;return -1;}return static_cast<int>(++*p);}
std::uint64_t process_birth(DWORD pid){HANDLE p=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE,FALSE,pid);if(!p)return 0;FILETIME c,e,k,u;bool ok=WaitForSingleObject(p,0)==WAIT_TIMEOUT&&GetProcessTimes(p,&c,&e,&k,&u);CloseHandle(p);return ok?(std::uint64_t(c.dwHighDateTime)<<32)|c.dwLowDateTime:0;}
#pragma pack(push,4)
struct Owner{std::uint32_t pid,count;std::uint64_t birth;};
struct ShmMeta{std::uint32_t magic,size;std::int32_t key,id,cpid,lpid;std::uint32_t removed;time_t atime,dtime,ctime;Owner owners[64];};
const std::size_t shm_header_size=65536;
static_assert(sizeof(ShmMeta)<shm_header_size&&sizeof(shmid_ds)==84,"Linux i386 shared-memory metadata ABI");
struct KeyIndex{std::uint32_t magic;std::int32_t id;};
#pragma pack(pop)
void sweep(ShmMeta& meta){for(auto& owner:meta.owners)if(owner.count&&process_birth(owner.pid)!=owner.birth)owner={};}
unsigned attachments(const ShmMeta& meta){unsigned count=0;for(const auto& owner:meta.owners)count+=owner.count;return count;}
struct ShmView{
    bip::shared_memory_object object;bip::mapped_region region;int id;
    ShmView(const std::string& name,int number,bool readonly):object(bip::open_only,name.c_str(),bip::read_write),region(object,readonly?bip::read_only:bip::read_write),id(number){}
};
std::mutex view_gate;
std::map<const void*,std::unique_ptr<ShmView>> shm_views;
struct FileView{void* base;std::size_t mapped_length,user_length;};
std::map<void*,FileView> file_views;
struct AdvisoryRange{std::uint64_t start,length;int type;};
struct AdvisoryFile{
    bip::shared_memory_object file;std::mutex gate;std::vector<AdvisoryRange> ranges;
    explicit AdvisoryFile(const std::string& name):file(bip::open_or_create,name.c_str(),bip::read_write){}
};
std::mutex advisory_gate;
std::map<std::string,std::shared_ptr<AdvisoryFile>> record_locks;
std::map<int,std::shared_ptr<AdvisoryFile>> description_locks;
std::string file_identity(int fd){HANDLE handle=reinterpret_cast<HANDLE>(_get_osfhandle(fd));BY_HANDLE_FILE_INFORMATION info{};if(handle==INVALID_HANDLE_VALUE||!GetFileInformationByHandle(handle,&info))return "";char text[64];std::snprintf(text,sizeof(text),"%08lx-%08lx-%08lx",info.dwVolumeSerialNumber,info.nFileIndexHigh,info.nFileIndexLow);return text;}
void release_advisory(AdvisoryFile& file){for(const auto& range:file.ranges){OVERLAPPED position{};position.Offset=static_cast<DWORD>(range.start);position.OffsetHigh=static_cast<DWORD>(range.start>>32);std::uint64_t length=range.length?range.length:0xffffffffffffffffull-range.start;UnlockFileEx(file.file.get_mapping_handle().handle,0,static_cast<DWORD>(length),static_cast<DWORD>(length>>32),&position);}file.ranges.clear();}
}

extern "C" int shm_open(const char* path,int flags,mode_t){
    if(!path||!*path){errno=EINVAL;return -1;}
    try{
        std::string name=posix_name(path);NamedLock guard(name+"-open");bip::shared_memory_object object;
        bool create=(flags&(0x40|O_CREAT))!=0,exclusive=(flags&(0x80|O_EXCL))!=0;auto mode=(flags&3)?bip::read_write:bip::read_only;
        if(create&&exclusive)object=bip::shared_memory_object(bip::create_only,name.c_str(),mode);
        else if(create)object=bip::shared_memory_object(bip::open_or_create,name.c_str(),mode);
        else object=bip::shared_memory_object(bip::open_only,name.c_str(),mode);
        if(flags&0x200)object.truncate(0);
        HANDLE duplicate=nullptr;if(!DuplicateHandle(GetCurrentProcess(),object.get_mapping_handle().handle,GetCurrentProcess(),&duplicate,0,FALSE,DUPLICATE_SAME_ACCESS)){errno=EIO;return -1;}
        int fd=_open_osfhandle(reinterpret_cast<intptr_t>(duplicate),((flags&3)?_O_RDWR:_O_RDONLY)|_O_BINARY);if(fd<0)CloseHandle(duplicate);return fd;
    }catch(const bip::interprocess_exception& error){if(error.get_native_error()==ERROR_USER_MAPPED_FILE)std::fprintf(stderr,"shm_open mapped-file conflict: name=%s flags=0x%x\n",path,flags);return ipc_error(error);}catch(...){errno=EIO;return -1;}
}
extern "C" int shm_unlink(const char* path){if(!path||!*path){errno=EINVAL;return -1;}bool ok=bip::shared_memory_object::remove(posix_name(path).c_str());if(!ok)errno=ENOENT;return ok?0:-1;}

extern "C" void* dnf_mmap64(void* address,std::size_t length,int prot,int flags,int fd,std::int64_t offset){
    if(!length||offset<0||(offset&4095)||((flags&3)!=MAP_SHARED&&(flags&3)!=MAP_PRIVATE)||(flags&MAP_FIXED)||address){errno=EINVAL;return MAP_FAILED;}
    bool anonymous=(flags&MAP_ANONYMOUS)!=0;if(!anonymous&&fd<0){errno=EBADF;return MAP_FAILED;}
    HANDLE file=anonymous?INVALID_HANDLE_VALUE:reinterpret_cast<HANDLE>(_get_osfhandle(fd));if(!anonymous&&file==INVALID_HANDLE_VALUE){errno=EBADF;return MAP_FAILED;}
    bool copy=!anonymous&&(flags&MAP_PRIVATE),execute=(prot&PROT_EXEC)!=0,write=(prot&PROT_WRITE)!=0;
    DWORD protection=execute?(copy?PAGE_EXECUTE_WRITECOPY:(write?PAGE_EXECUTE_READWRITE:PAGE_EXECUTE_READ)):(copy?PAGE_WRITECOPY:(write?PAGE_READWRITE:PAGE_READONLY));
    std::uint64_t total=anonymous?length:0;HANDLE mapping=CreateFileMappingW(file,nullptr,protection,static_cast<DWORD>(total>>32),static_cast<DWORD>(total),nullptr);
    if(!mapping){errno=GetLastError()==ERROR_ACCESS_DENIED?EACCES:ENOMEM;return MAP_FAILED;}
    SYSTEM_INFO info;GetSystemInfo(&info);std::uint64_t aligned=std::uint64_t(offset)/info.dwAllocationGranularity*info.dwAllocationGranularity;std::size_t delta=static_cast<std::size_t>(offset-aligned);
    if(length>SIZE_MAX-delta){CloseHandle(mapping);errno=ENOMEM;return MAP_FAILED;}
    DWORD access=copy?FILE_MAP_COPY:(write?FILE_MAP_WRITE:FILE_MAP_READ);if(execute)access|=FILE_MAP_EXECUTE;
    void* base=MapViewOfFile(mapping,access,static_cast<DWORD>(aligned>>32),static_cast<DWORD>(aligned),length+delta);CloseHandle(mapping);
    if(!base){errno=ENOMEM;return MAP_FAILED;}void* result=static_cast<unsigned char*>(base)+delta;
    if(!prot){DWORD previous;if(!VirtualProtect(result,length,PAGE_NOACCESS,&previous)){UnmapViewOfFile(base);errno=EACCES;return MAP_FAILED;}}
    {std::lock_guard<std::mutex> guard(view_gate);file_views[result]={base,length+delta,length};}return result;
}
extern "C" void* mmap(void* address,std::size_t length,int prot,int flags,int fd,off_t offset){return dnf_mmap64(address,length,prot,flags,fd,offset);}
extern "C" int munmap(void* address,std::size_t length){FileView view;{std::lock_guard<std::mutex> guard(view_gate);auto found=file_views.find(address);if(found==file_views.end()||found->second.user_length!=length){errno=EINVAL;return -1;}view=found->second;file_views.erase(found);}if(!UnmapViewOfFile(view.base)){errno=EINVAL;return -1;}return 0;}
extern "C" int mprotect(void* address,std::size_t length,int prot){if(!length)return 0;if(reinterpret_cast<std::uintptr_t>(address)&4095){errno=EINVAL;return -1;}DWORD value=(prot&PROT_EXEC)?((prot&PROT_WRITE)?PAGE_EXECUTE_READWRITE:((prot&PROT_READ)?PAGE_EXECUTE_READ:PAGE_EXECUTE)):((prot&PROT_WRITE)?PAGE_READWRITE:((prot&PROT_READ)?PAGE_READONLY:PAGE_NOACCESS));DWORD previous;if(!VirtualProtect(address,length,value,&previous)){errno=EACCES;return -1;}return 0;}
extern "C" int msync(void* address,std::size_t length,int flags){if((flags&~(MS_SYNC|MS_ASYNC))||((flags&MS_SYNC)&&(flags&MS_ASYNC))){errno=EINVAL;return -1;}if(!FlushViewOfFile(address,length)){errno=EIO;return -1;}return 0;}
extern "C" int madvise(void*,std::size_t,int){errno=ENOTSUP;return -1;}
extern "C" key_t ftok(const char* path,int project){HANDLE handle=CreateFileA(path,FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS,nullptr);if(handle==INVALID_HANDLE_VALUE){errno=ENOENT;return -1;}BY_HANDLE_FILE_INFORMATION info;bool ok=GetFileInformationByHandle(handle,&info)!=0;CloseHandle(handle);if(!ok){errno=EIO;return -1;}return static_cast<key_t>((info.nFileIndexLow&0xffffu)|((info.dwVolumeSerialNumber&255u)<<16)|((project&255u)<<24));}

extern "C" int shmget(key_t key,std::size_t size,int flags){
    try{
        NamedLock key_lock(keyed("shm-key-lock-",key));Object index_object(keyed("shm-key-",key),sizeof(KeyIndex),true);auto& index=*static_cast<KeyIndex*>(index_object.address());
        if(key!=IPC_PRIVATE&&index.magic==0x53484d31u&&index.id){
            try{Object existing(keyed("shm-",index.id),0,false);auto& meta=*static_cast<ShmMeta*>(existing.address());if(meta.removed)index.id=0;else{if((flags&IPC_CREAT)&&(flags&IPC_EXCL)){errno=EEXIST;return -1;}if(size>meta.size){errno=EINVAL;return -1;}return index.id;}}
            catch(const bip::interprocess_exception& error){if(error.get_error_code()!=bip::not_found_error)return ipc_error(error);index.id=0;}
        }
        if(key!=IPC_PRIVATE&&!(flags&IPC_CREAT)){errno=ENOENT;return -1;}if(!size||size>0x7fff0000u){errno=EINVAL;return -1;}
        int id=next_id();if(id<0)return -1;Object segment(keyed("shm-",id),shm_header_size+size,true);auto& meta=*static_cast<ShmMeta*>(segment.address());
        std::memset(&meta,0,sizeof(meta));meta.magic=0x53484d31u;meta.size=size;meta.id=id;meta.key=key;meta.cpid=GetCurrentProcessId();meta.ctime=std::time(nullptr);
        if(key!=IPC_PRIVATE){index.magic=0x53484d31u;index.id=id;}return id;
    }catch(const bip::interprocess_exception& error){return ipc_error(error);}catch(...){errno=EIO;return -1;}
}
extern "C" void* shmat(int id,const void* address,int flags){
    if(address||(flags&~SHM_RDONLY)){errno=EINVAL;return reinterpret_cast<void*>(-1);}
    try{
        NamedLock lock(keyed("shm-lock-",id));Object metadata(keyed("shm-",id),0,false);auto& meta=*static_cast<ShmMeta*>(metadata.address());if(meta.magic!=0x53484d31u||meta.id!=id){errno=EINVAL;return reinterpret_cast<void*>(-1);}sweep(meta);
        DWORD pid=GetCurrentProcessId();std::uint64_t birth=process_birth(pid);Owner* chosen=nullptr;for(auto& owner:meta.owners)if(owner.pid==pid&&owner.birth==birth&&owner.count){chosen=&owner;break;}
        if(!chosen)for(auto& owner:meta.owners)if(!owner.count){chosen=&owner;break;}if(!chosen){errno=ENOMEM;return reinterpret_cast<void*>(-1);}
        std::unique_ptr<ShmView> view(new ShmView(keyed("shm-",id),id,(flags&SHM_RDONLY)!=0));void* result=static_cast<unsigned char*>(view->region.get_address())+shm_header_size;
        {std::lock_guard<std::mutex> guard(view_gate);shm_views.emplace(result,std::move(view));}
        if(!chosen->count){chosen->pid=pid;chosen->birth=birth;}++chosen->count;meta.lpid=pid;meta.atime=std::time(nullptr);return result;
    }catch(const bip::interprocess_exception& error){ipc_error(error);return reinterpret_cast<void*>(-1);}catch(...){errno=EIO;return reinterpret_cast<void*>(-1);}
}
extern "C" int shmdt(const void* address){
    std::unique_ptr<ShmView> view;{std::lock_guard<std::mutex> guard(view_gate);auto found=shm_views.find(address);if(found==shm_views.end()){errno=EINVAL;return -1;}view=std::move(found->second);shm_views.erase(found);}
    try{NamedLock lock(keyed("shm-lock-",view->id));Object metadata(keyed("shm-",view->id),0,false);auto& meta=*static_cast<ShmMeta*>(metadata.address());sweep(meta);DWORD pid=GetCurrentProcessId();auto birth=process_birth(pid);for(auto& owner:meta.owners)if(owner.pid==pid&&owner.birth==birth&&owner.count){--owner.count;break;}meta.lpid=pid;meta.dtime=std::time(nullptr);if(meta.removed&&!attachments(meta))bip::shared_memory_object::remove(keyed("shm-",view->id).c_str());return 0;}
    catch(const bip::interprocess_exception& error){return ipc_error(error);}catch(...){errno=EIO;return -1;}
}
extern "C" int shmctl(int id,int command,shmid_ds* result){
    try{
        Object metadata(keyed("shm-",id),0,false);auto& meta=*static_cast<ShmMeta*>(metadata.address());if(meta.magic!=0x53484d31u||meta.id!=id){errno=EINVAL;return -1;}
        // Always key -> segment, matching shmget, to prevent lock inversion.
        NamedLock key_lock(keyed("shm-key-lock-",meta.key));NamedLock lock(keyed("shm-lock-",id));sweep(meta);command&=~256;
        if(command==IPC_STAT){if(!result){errno=EFAULT;return -1;}std::memset(result,0,sizeof(*result));result->shm_perm.__key=meta.key;result->shm_perm.mode=0666;result->shm_segsz=meta.size;result->shm_cpid=meta.cpid;result->shm_lpid=meta.lpid;result->shm_atime=meta.atime;result->shm_dtime=meta.dtime;result->shm_ctime=meta.ctime;result->shm_nattch=attachments(meta);return 0;}
        if(command==IPC_RMID){meta.removed=1;if(meta.key!=IPC_PRIVATE){Object index_object(keyed("shm-key-",meta.key),sizeof(KeyIndex),true);auto& index=*static_cast<KeyIndex*>(index_object.address());if(index.id==id)index.id=0;}if(!attachments(meta))bip::shared_memory_object::remove(keyed("shm-",id).c_str());return 0;}
        errno=ENOTSUP;return -1;
    }catch(const bip::interprocess_exception& error){ipc_error(error);if(errno==ENOENT)errno=EINVAL;return -1;}catch(...){errno=EIO;return -1;}
}

extern "C" int dnf_advisory_lock(int fd,int type,std::uint64_t start,std::uint64_t length,int blocking,int description){
    try{auto identity=file_identity(fd);if(identity.empty()){errno=EBADF;return -1;}std::shared_ptr<AdvisoryFile> file;
        {std::lock_guard<std::mutex> guard(advisory_gate);if(description){auto& found=description_locks[fd];if(!found)found.reset(new AdvisoryFile(ipc_prefix()+"flock-"+identity));file=found;}else{auto& found=record_locks[identity];if(!found)found.reset(new AdvisoryFile(ipc_prefix()+"fcntl-"+identity));file=found;}}
        std::lock_guard<std::mutex> guard(file->gate);OVERLAPPED position{};position.Offset=static_cast<DWORD>(start);position.OffsetHigh=static_cast<DWORD>(start>>32);std::uint64_t bytes=length?length:0xffffffffffffffffull-start;
        for(auto it=file->ranges.begin();it!=file->ranges.end();++it)if(it->start==start&&it->length==length){
            if(type==it->type)return 0;if(type!=2){errno=ENOTSUP;return -1;}BOOL ok=UnlockFileEx(file->file.get_mapping_handle().handle,0,static_cast<DWORD>(bytes),static_cast<DWORD>(bytes>>32),&position);if(!ok){errno=EIO;return -1;}file->ranges.erase(it);return 0;}
        if(type==2)return 0;if(type!=0&&type!=1){errno=EINVAL;return -1;}
        // Use a separate kernel-locked file: Unix advisory locks must never
        // prevent the SDK mapping or extending the protected data file.
        BOOL ok=LockFileEx(file->file.get_mapping_handle().handle,(type==1?LOCKFILE_EXCLUSIVE_LOCK:0)|(blocking?0:LOCKFILE_FAIL_IMMEDIATELY),0,static_cast<DWORD>(bytes),static_cast<DWORD>(bytes>>32),&position);
        if(!ok){errno=GetLastError()==ERROR_LOCK_VIOLATION?EAGAIN:EIO;return -1;}file->ranges.push_back({start,length,type});return 0;
    }catch(const bip::interprocess_exception& error){return ipc_error(error);}catch(...){errno=EIO;return -1;}
}
extern "C" void dnf_advisory_before_close(int fd){
    auto identity=file_identity(fd);if(identity.empty())return;std::shared_ptr<AdvisoryFile> record,description;
    {std::lock_guard<std::mutex> guard(advisory_gate);auto by_file=record_locks.find(identity);if(by_file!=record_locks.end())record=by_file->second;auto by_fd=description_locks.find(fd);if(by_fd!=description_locks.end()){description=by_fd->second;description_locks.erase(by_fd);}}
    if(record){std::lock_guard<std::mutex> guard(record->gate);release_advisory(*record);}if(description){std::lock_guard<std::mutex> guard(description->gate);release_advisory(*description);}
}
extern "C" int flock(int fd,int operation){int mode=operation&~LOCK_NB;if(mode!=LOCK_UN&&mode!=LOCK_SH&&mode!=LOCK_EX){errno=EINVAL;return -1;}return dnf_advisory_lock(fd,mode==LOCK_UN?2:(mode==LOCK_EX?1:0),0,0,!(operation&LOCK_NB),1);
}

namespace {
const unsigned sem_limit=64,owner_limit=64;
#pragma pack(push,4)
struct SemOwner{std::uint32_t pid;std::uint64_t birth;std::int32_t undo[sem_limit];};
struct SemWaiter{std::uint32_t pid,tid;std::uint64_t birth;std::uint16_t number,zero;};
struct SemMeta{std::uint32_t magic,count,removed;std::int32_t key,id;time_t otime,ctime;std::uint16_t values[sem_limit];std::uint32_t last_pid[sem_limit];SemOwner owners[owner_limit];SemWaiter waiters[256];};
#pragma pack(pop)
static_assert(sizeof(SemMeta)<65536&&sizeof(semid_ds)==64,"Linux i386 semaphore metadata");
struct SemEvent{
    HANDLE handle;
    explicit SemEvent(int id):handle(CreateEventA(nullptr,TRUE,FALSE,("Local\\"+keyed("sem-change-",id)).c_str())){if(!handle)throw std::runtime_error("semaphore change event failed");}
    ~SemEvent(){CloseHandle(handle);}
};
void sem_sweep(SemMeta& meta,HANDLE changed){
    bool update=false;for(auto& owner:meta.owners)if(owner.pid&&process_birth(owner.pid)!=owner.birth){for(unsigned i=0;i<meta.count;++i)if(owner.undo[i]){long long value=static_cast<long long>(meta.values[i])+owner.undo[i];meta.values[i]=static_cast<std::uint16_t>((std::max)(0ll,(std::min)(32767ll,value)));meta.last_pid[i]=owner.pid;update=true;}owner={};}
    for(auto& waiter:meta.waiters)if(waiter.pid&&process_birth(waiter.pid)!=waiter.birth)waiter={};if(update)SetEvent(changed);
}
SemOwner* sem_owner(SemMeta& meta){auto pid=GetCurrentProcessId();auto birth=process_birth(pid);for(auto& owner:meta.owners)if(owner.pid==pid&&owner.birth==birth)return &owner;for(auto& owner:meta.owners)if(!owner.pid){owner.pid=pid;owner.birth=birth;return &owner;}return nullptr;}
}
extern "C" int semget(key_t key,int count,int flags){
    if(count<0||count>static_cast<int>(sem_limit)){errno=EINVAL;return -1;}
    try{NamedLock key_lock(keyed("sem-key-lock-",key));Object index_object(keyed("sem-key-",key),sizeof(KeyIndex),true);auto& index=*static_cast<KeyIndex*>(index_object.address());
        if(key!=IPC_PRIVATE&&index.magic==0x53454d31u&&index.id){try{Object object(keyed("sem-",index.id),0,false);auto& meta=*static_cast<SemMeta*>(object.address());if(!meta.removed){if((flags&IPC_CREAT)&&(flags&IPC_EXCL)){errno=EEXIST;return -1;}if(count>static_cast<int>(meta.count)){errno=EINVAL;return -1;}return index.id;}index.id=0;}catch(const bip::interprocess_exception& error){if(error.get_error_code()!=bip::not_found_error)return ipc_error(error);index.id=0;}}
        if(key!=IPC_PRIVATE&&!(flags&IPC_CREAT)){errno=ENOENT;return -1;}if(!count){errno=EINVAL;return -1;}int id=next_id();if(id<0)return -1;Object object(keyed("sem-",id),sizeof(SemMeta),true);auto& meta=*static_cast<SemMeta*>(object.address());std::memset(&meta,0,sizeof(meta));meta.magic=0x53454d31u;meta.key=key;meta.id=id;meta.count=count;meta.ctime=std::time(nullptr);if(key!=IPC_PRIVATE){index.magic=0x53454d31u;index.id=id;}return id;
    }catch(const bip::interprocess_exception& error){return ipc_error(error);}catch(...){errno=EIO;return -1;}
}
extern "C" int semop(int id,sembuf* operations,std::size_t count){
    if(!operations||!count||count>64){errno=EINVAL;return -1;}
    try{Object object(keyed("sem-",id),0,false);auto& meta=*static_cast<SemMeta*>(object.address());SemEvent changed(id);if(meta.magic!=0x53454d31u||meta.id!=id){errno=EINVAL;return -1;}
        for(;;){int blocked=-1;bool undo_needed=false;std::uint16_t values[sem_limit];
            {NamedLock lock(keyed("sem-lock-",id));if(meta.removed){errno=43;return -1;}sem_sweep(meta,changed.handle);std::memcpy(values,meta.values,sizeof(values));
                for(std::size_t i=0;i<count;++i){const auto& op=operations[i];if(op.sem_num>=meta.count||(op.sem_flg&~(IPC_NOWAIT|SEM_UNDO))){errno=EINVAL;return -1;}int value=values[op.sem_num];if((op.sem_op<0&&value+op.sem_op<0)||(!op.sem_op&&value)){if(op.sem_flg&IPC_NOWAIT){errno=EAGAIN;return -1;}blocked=static_cast<int>(i);break;}if(value+op.sem_op>32767){errno=ERANGE;return -1;}values[op.sem_num]=static_cast<std::uint16_t>(value+op.sem_op);undo_needed|=(op.sem_flg&SEM_UNDO)&&op.sem_op;}
                auto pid=GetCurrentProcessId(),tid=GetCurrentThreadId();for(auto& waiter:meta.waiters)if(waiter.pid==pid&&waiter.tid==tid)waiter={};
                if(blocked<0){SemOwner* owner=undo_needed?sem_owner(meta):nullptr;if(undo_needed&&!owner){errno=ENOSPC;return -1;}std::int32_t undo[sem_limit]={};if(owner)std::memcpy(undo,owner->undo,sizeof(undo));for(std::size_t i=0;i<count;++i)if(operations[i].sem_flg&SEM_UNDO){unsigned number=operations[i].sem_num;undo[number]-=operations[i].sem_op;if(undo[number]<-32767||undo[number]>32767){errno=ERANGE;return -1;}}
                    if(owner)std::memcpy(owner->undo,undo,sizeof(undo));std::memcpy(meta.values,values,sizeof(values));for(std::size_t i=0;i<count;++i)meta.last_pid[operations[i].sem_num]=pid;meta.otime=std::time(nullptr);SetEvent(changed.handle);return 0;}
                SemWaiter* slot=nullptr;for(auto& waiter:meta.waiters)if(!waiter.pid){slot=&waiter;break;}if(!slot){errno=ENOSPC;return -1;}slot->pid=pid;slot->tid=tid;slot->birth=process_birth(pid);slot->number=operations[blocked].sem_num;slot->zero=operations[blocked].sem_op==0;ResetEvent(changed.handle);
            }
            DWORD wait=WaitForSingleObject(changed.handle,100);if(wait!=WAIT_OBJECT_0&&wait!=WAIT_TIMEOUT){errno=EIO;return -1;}
        }
    }catch(const bip::interprocess_exception& error){ipc_error(error);if(errno==ENOENT)errno=EINVAL;return -1;}catch(...){errno=EIO;return -1;}
}
extern "C" int semctl(int id,int number,int command,...){
    std::uintptr_t argument=0;if((command&~256)==SETVAL||(command&~256)==SETALL||(command&~256)==GETALL||(command&~256)==IPC_STAT||(command&~256)==IPC_SET){va_list ap;va_start(ap,command);argument=va_arg(ap,std::uintptr_t);va_end(ap);}command&=~256;
    try{Object object(keyed("sem-",id),0,false);auto& meta=*static_cast<SemMeta*>(object.address());if(meta.magic!=0x53454d31u||meta.id!=id){errno=EINVAL;return -1;}
        NamedLock key_lock(keyed("sem-key-lock-",meta.key));NamedLock lock(keyed("sem-lock-",id));SemEvent changed(id);if(meta.removed){errno=EINVAL;return -1;}sem_sweep(meta,changed.handle);
        if(command==IPC_RMID){meta.removed=1;if(meta.key!=IPC_PRIVATE){Object index_object(keyed("sem-key-",meta.key),sizeof(KeyIndex),true);auto& index=*static_cast<KeyIndex*>(index_object.address());if(index.id==id)index.id=0;}SetEvent(changed.handle);bip::shared_memory_object::remove(keyed("sem-",id).c_str());return 0;}
        if(command==IPC_STAT){auto out=reinterpret_cast<semid_ds*>(argument);if(!out){errno=EFAULT;return -1;}std::memset(out,0,sizeof(*out));out->sem_perm.__key=meta.key;out->sem_perm.mode=0666;out->sem_nsems=meta.count;out->sem_otime=meta.otime;out->sem_ctime=meta.ctime;return 0;}
        if(command==GETALL||command==SETALL){auto values=reinterpret_cast<unsigned short*>(argument);if(!values){errno=EFAULT;return -1;}if(command==GETALL){std::memcpy(values,meta.values,meta.count*sizeof(*values));return 0;}for(unsigned i=0;i<meta.count;++i)if(values[i]>32767){errno=ERANGE;return -1;}std::memcpy(meta.values,values,meta.count*sizeof(*values));for(auto& owner:meta.owners)owner={};meta.ctime=std::time(nullptr);SetEvent(changed.handle);return 0;}
        if(number<0||number>=static_cast<int>(meta.count)){errno=EINVAL;return -1;}
        if(command==GETVAL)return meta.values[number];if(command==GETPID)return meta.last_pid[number];
        if(command==GETNCNT||command==GETZCNT){unsigned waiting=0;for(const auto& waiter:meta.waiters)if(waiter.pid&&waiter.number==number&&bool(waiter.zero)==(command==GETZCNT))++waiting;return waiting;}
        if(command==SETVAL){if(argument>32767){errno=ERANGE;return -1;}meta.values[number]=static_cast<std::uint16_t>(argument);meta.last_pid[number]=GetCurrentProcessId();for(auto& owner:meta.owners)owner.undo[number]=0;meta.ctime=std::time(nullptr);SetEvent(changed.handle);return 0;}errno=ENOTSUP;return -1;
    }catch(const bip::interprocess_exception& error){ipc_error(error);if(errno==ENOENT)errno=EINVAL;return -1;}catch(...){errno=EIO;return -1;}
}
