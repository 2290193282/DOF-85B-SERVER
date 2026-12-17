#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <pthread.h>
#include <cstring>
#include <mutex>
#include <cerrno>
#include "glibc_abi.hpp"
#include "stack.hpp"
#include <memory>
namespace dnf { namespace tss {
namespace {
const int native_timeout=ETIMEDOUT,native_deadlock=EDEADLK;
int result(int error){return error==native_timeout?110:(error==native_deadlock?35:error);}
struct Mutex{pthread_mutex_t native;unsigned char reserved[20];};
struct Rwlock{pthread_rwlock_t native;unsigned char reserved[28];};
struct RwAttr{int kind,shared;};
std::mutex initialization;
struct Start{void*(*function)(void*);void* argument;};
void* start_thread(void* value){std::unique_ptr<Start> entry(static_cast<Start*>(value));auto function=entry->function;void* argument=entry->argument;entry.reset();dnf_tss_prepare_stack();return function(argument);}
int create_thread(pthread_t* thread,const pthread_attr_t* attr,void*(*function)(void*),void* argument){std::unique_ptr<Start> entry(new Start{function,argument});int error=pthread_create(thread,attr,start_thread,entry.get());if(!error)entry.release();return result(error);}
int mutex_attr_init(unsigned* a){*a=0;return 0;}
int mutex_attr_type(unsigned* a,int kind){if(kind<0||kind>3)return EINVAL;*a=(*a&~3u)|kind;return 0;}
int mutex_attr_gettype(const unsigned* a,int* kind){*kind=*a&3u;return 0;}
int mutex_attr_shared(unsigned* a,int shared){if(shared!=0&&shared!=1)return EINVAL;*a=(*a&~128u)|(shared?128u:0u);return 0;}
int mutex_attr_getshared(const unsigned* a,int* shared){*shared=(*a&128u)?1:0;return 0;}
int mutex_attr_destroy(unsigned*){return 0;}
int mutex_init(Mutex* value,const unsigned* attributes){
    unsigned kind=attributes?*attributes:0;if(kind&128u)return 95;
    std::memset(value,0,sizeof(*value));pthread_mutexattr_t native;int error=pthread_mutexattr_init(&native);if(error)return result(error);
    unsigned type=kind&3u;error=pthread_mutexattr_settype(&native,type==1?PTHREAD_MUTEX_RECURSIVE:(type==2?PTHREAD_MUTEX_ERRORCHECK:PTHREAD_MUTEX_NORMAL));
    if(!error)error=pthread_mutex_init(&value->native,&native);pthread_mutexattr_destroy(&native);std::memcpy(value->reserved+8,&kind,4);return result(error);
}
int mutex_prepare(Mutex* value){std::lock_guard<std::mutex> guard(initialization);if(value->native)return 0;unsigned kind=0;std::memcpy(&kind,value->reserved+8,4);return mutex_init(value,&kind);}
int mutex_lock(Mutex* value){int error=mutex_prepare(value);return error?error:result(pthread_mutex_lock(&value->native));}
int mutex_try(Mutex* value){int error=mutex_prepare(value);return error?error:result(pthread_mutex_trylock(&value->native));}
int mutex_timed(Mutex* value,const timespec* deadline){int error=mutex_prepare(value);return error?error:result(pthread_mutex_timedlock(&value->native,deadline));}
int mutex_unlock(Mutex* value){return value->native?result(pthread_mutex_unlock(&value->native)):EINVAL;}
int mutex_destroy(Mutex* value){return value->native?result(pthread_mutex_destroy(&value->native)):0;}
int rw_attr_init(RwAttr* a){a->kind=a->shared=0;return 0;}
int rw_attr_destroy(RwAttr*){return 0;}
int rw_attr_shared(RwAttr* a,int shared){if(shared!=0&&shared!=1)return EINVAL;a->shared=shared;return 0;}
int rw_attr_getshared(const RwAttr* a,int* shared){*shared=a->shared;return 0;}
int rw_init(Rwlock* value,const RwAttr* a){if(a&&a->shared)return 95;std::memset(value,0,sizeof(*value));return result(pthread_rwlock_init(&value->native,nullptr));}
int rw_prepare(Rwlock* value){std::lock_guard<std::mutex> guard(initialization);return value->native?0:rw_init(value,nullptr);}
int rw_read(Rwlock* value){int error=rw_prepare(value);return error?error:result(pthread_rwlock_rdlock(&value->native));}
int rw_write(Rwlock* value){int error=rw_prepare(value);return error?error:result(pthread_rwlock_wrlock(&value->native));}
int rw_tryread(Rwlock* value){int error=rw_prepare(value);return error?error:result(pthread_rwlock_tryrdlock(&value->native));}
int rw_trywrite(Rwlock* value){int error=rw_prepare(value);return error?error:result(pthread_rwlock_trywrlock(&value->native));}
int rw_timedread(Rwlock* value,const timespec* deadline){int error=rw_prepare(value);return error?error:result(pthread_rwlock_timedrdlock(&value->native,deadline));}
int rw_timedwrite(Rwlock* value,const timespec* deadline){int error=rw_prepare(value);return error?error:result(pthread_rwlock_timedwrlock(&value->native,deadline));}
int rw_unlock(Rwlock* value){return value->native?result(pthread_rwlock_unlock(&value->native)):EINVAL;}
int rw_destroy(Rwlock* value){return value->native?result(pthread_rwlock_destroy(&value->native)):0;}
int attr_detached(pthread_attr_t* attr,int value){if(value!=0&&value!=1)return EINVAL;return result(pthread_attr_setdetachstate(attr,value?PTHREAD_CREATE_DETACHED:PTHREAD_CREATE_JOINABLE));}
int attr_getdetached(const pthread_attr_t* attr,int* value){int native=0;int error=pthread_attr_getdetachstate(attr,&native);if(!error)*value=native==PTHREAD_CREATE_DETACHED;return result(error);}
int attr_inherit(pthread_attr_t* attr,int value){if(value!=0&&value!=1)return EINVAL;return result(pthread_attr_setinheritsched(attr,value?PTHREAD_EXPLICIT_SCHED:PTHREAD_INHERIT_SCHED));}
}
void* ResolveThreadImport(const char* name){
#define MAP(symbol,target) if(std::strcmp(name,symbol)==0)return reinterpret_cast<void*>(&target)
    MAP("pthread_mutex_init",mutex_init);MAP("pthread_mutex_destroy",mutex_destroy);MAP("pthread_mutex_lock",mutex_lock);MAP("pthread_mutex_trylock",mutex_try);MAP("pthread_mutex_timedlock",mutex_timed);MAP("pthread_mutex_unlock",mutex_unlock);
    MAP("pthread_create",create_thread);
    MAP("pthread_mutexattr_init",mutex_attr_init);MAP("pthread_mutexattr_destroy",mutex_attr_destroy);MAP("pthread_mutexattr_settype",mutex_attr_type);MAP("pthread_mutexattr_gettype",mutex_attr_gettype);MAP("pthread_mutexattr_setpshared",mutex_attr_shared);MAP("pthread_mutexattr_getpshared",mutex_attr_getshared);
    MAP("pthread_rwlockattr_init",rw_attr_init);MAP("pthread_rwlockattr_destroy",rw_attr_destroy);MAP("pthread_rwlockattr_setpshared",rw_attr_shared);MAP("pthread_rwlockattr_getpshared",rw_attr_getshared);
    MAP("pthread_rwlock_init",rw_init);MAP("pthread_rwlock_destroy",rw_destroy);MAP("pthread_rwlock_rdlock",rw_read);MAP("pthread_rwlock_wrlock",rw_write);MAP("pthread_rwlock_tryrdlock",rw_tryread);MAP("pthread_rwlock_trywrlock",rw_trywrite);MAP("pthread_rwlock_timedrdlock",rw_timedread);MAP("pthread_rwlock_timedwrlock",rw_timedwrite);MAP("pthread_rwlock_unlock",rw_unlock);
    MAP("pthread_attr_setdetachstate",attr_detached);MAP("pthread_attr_getdetachstate",attr_getdetached);MAP("pthread_attr_setinheritsched",attr_inherit);
#undef MAP
    return nullptr;
}
} }
