#pragma once
#ifndef DF_LEGACY_RUNTIME_ENTRY
#ifndef _WIN32
#error This prelude is only for the native Windows legacy build.
#endif
#define WIN32_LEAN_AND_MEAN 1
#define NOMINMAX 1
#ifndef FD_SETSIZE
#define FD_SETSIZE 1024
#endif
#include <bits/stdc++.h>
#include <pthread.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <direct.h>
#include <libgen.h>
#include "socket_api.hpp"
#include <aclapi.h>
#include <shellapi.h>
#include <iphlpapi.h>
#ifdef DNF_USE_WINDOWS_MYSQL
#include "windows_mysql_api.hpp"
#endif

// Preserve Linux i386 public typedef identities after the native CRT and C++
// headers have been frozen. The backend still uses the actual Windows types.
typedef unsigned int dnf_mode_t;
typedef unsigned long dnf_thread_t;
typedef long suseconds_t;
inline int dnf_thread_create(dnf_thread_t* result,const pthread_attr_t* attributes,void*(*entry)(void*),void* argument){::pthread_t native{};int status=::pthread_create(&native,attributes,entry,argument);if(!status&&result)*result=static_cast<dnf_thread_t>(native);return status;}
#define mode_t dnf_mode_t
#define pthread_t dnf_thread_t
#define pthread_create dnf_thread_create

// Freeze all standard-library headers before adapting the legacy application's
// pthread storage. libstdc++ itself continues to use native winpthreads types.
struct dnf_mutex { union { struct { ::pthread_mutex_t native; unsigned char reserved[20]; }; struct { int __lock; unsigned __count; int __owner,__kind; unsigned __nusers; int __spins; } __data; }; };
struct dnf_cond { ::pthread_cond_t native; unsigned char reserved[44]; };
struct dnf_rwlock { ::pthread_rwlock_t native; unsigned char reserved[28]; };
inline int dnf_mutex_init(dnf_mutex* p,const pthread_mutexattr_t* a) { std::memset(p,0,sizeof(*p));return ::pthread_mutex_init(&p->native,a); }
inline int dnf_mutex_destroy(dnf_mutex* p) { return ::pthread_mutex_destroy(&p->native); }
inline int dnf_mutex_lock(dnf_mutex* p) { return ::pthread_mutex_lock(&p->native); }
inline int dnf_mutex_trylock(dnf_mutex* p) { return ::pthread_mutex_trylock(&p->native); }
inline int dnf_mutex_timedlock(dnf_mutex* p,const timespec* t) { int r=::pthread_mutex_timedlock(&p->native,t);return r==ETIMEDOUT?110:r; }
inline int dnf_mutex_unlock(dnf_mutex* p) { return ::pthread_mutex_unlock(&p->native); }
inline int dnf_cond_init(dnf_cond* p,const pthread_condattr_t* a) { std::memset(p,0,sizeof(*p));return ::pthread_cond_init(&p->native,a); }
inline int dnf_cond_destroy(dnf_cond* p) { return ::pthread_cond_destroy(&p->native); }
inline int dnf_cond_wait(dnf_cond* p,dnf_mutex* m) { return ::pthread_cond_wait(&p->native,&m->native); }
inline int dnf_cond_timedwait(dnf_cond* p,dnf_mutex* m,const timespec* t) { int r=::pthread_cond_timedwait(&p->native,&m->native,t);return r==ETIMEDOUT?110:r; }
inline int dnf_cond_signal(dnf_cond* p) { return ::pthread_cond_signal(&p->native); }
inline int dnf_cond_broadcast(dnf_cond* p) { return ::pthread_cond_broadcast(&p->native); }
inline int dnf_rwlock_init(dnf_rwlock* p,const pthread_rwlockattr_t* a) { std::memset(p,0,sizeof(*p));return ::pthread_rwlock_init(&p->native,a); }
inline int dnf_rwlock_destroy(dnf_rwlock* p) { return ::pthread_rwlock_destroy(&p->native); }
inline int dnf_rwlock_rdlock(dnf_rwlock* p) { return ::pthread_rwlock_rdlock(&p->native); }
inline int dnf_rwlock_wrlock(dnf_rwlock* p) { return ::pthread_rwlock_wrlock(&p->native); }
inline int dnf_rwlock_unlock(dnf_rwlock* p) { return ::pthread_rwlock_unlock(&p->native); }
#define pthread_mutex_t dnf_mutex
#define pthread_mutex_init dnf_mutex_init
#define pthread_mutex_destroy dnf_mutex_destroy
#define pthread_mutex_lock dnf_mutex_lock
#define pthread_mutex_trylock dnf_mutex_trylock
#define pthread_mutex_timedlock dnf_mutex_timedlock
#define pthread_mutex_unlock dnf_mutex_unlock
#define pthread_cond_t dnf_cond
#define pthread_cond_init dnf_cond_init
#define pthread_cond_destroy dnf_cond_destroy
#define pthread_cond_wait dnf_cond_wait
#define pthread_cond_timedwait dnf_cond_timedwait
#define pthread_cond_signal dnf_cond_signal
#define pthread_cond_broadcast dnf_cond_broadcast
#define pthread_rwlock_t dnf_rwlock
#define pthread_rwlock_init dnf_rwlock_init
#define pthread_rwlock_destroy dnf_rwlock_destroy
#define pthread_rwlock_rdlock dnf_rwlock_rdlock
#define pthread_rwlock_wrlock dnf_rwlock_wrlock
#define pthread_rwlock_unlock dnf_rwlock_unlock
#undef PTHREAD_MUTEX_INITIALIZER
#undef PTHREAD_COND_INITIALIZER
#undef PTHREAD_RWLOCK_INITIALIZER
#define PTHREAD_MUTEX_INITIALIZER {0}
#define PTHREAD_COND_INITIALIZER {0,{0}}
#define PTHREAD_RWLOCK_INITIALIZER {0,{0}}
static_assert(sizeof(void*)==4 && sizeof(std::string)==4 && sizeof(std::map<int,int>)==24,"legacy i386 GNU ABI required");
static_assert(sizeof(dnf_mutex)==24 && sizeof(dnf_cond)==48 && sizeof(dnf_rwlock)==32,"legacy pthread storage sizes");

#ifndef O_NONBLOCK
#define O_NONBLOCK 0x800
#endif
// Application code and the retained vendor SDK use the same Linux flag values.
// Win32 CRT flags are translated only inside the backend.
#undef O_CREAT
#undef O_EXCL
#undef O_APPEND
#define O_CREAT 0x40
#define O_EXCL 0x80
#define O_APPEND 0x400
#ifndef O_CLOEXEC
#define O_CLOEXEC 0x80000
#endif
#ifndef F_GETFL
#define F_GETFL 3
#define F_SETFL 4
#define F_GETFD 1
#define F_SETFD 2
#define FD_CLOEXEC 1
#endif
extern "C" int fcntl(int,int,...);
extern "C" pid_t fork();
extern "C" pid_t setsid();
extern "C" int fsync(int);
extern "C" int ftruncate(int,long);
inline int mkdir(const char* path,mode_t) { return ::_mkdir(path); }
inline tm* localtime_r(const time_t* value,tm* result) { return ::localtime_s(result,value)==0?result:nullptr; }
inline tm* gmtime_r(const time_t* value,tm* result) { return ::gmtime_s(result,value)==0?result:nullptr; }
extern "C" char* strptime(const char*,const char*,tm*);
inline int* __errno_location() { return &errno; }
inline int wcscasecmp(const wchar_t* a,const wchar_t* b) { return ::_wcsicmp(a,b); }
inline int wcsncasecmp(const wchar_t* a,const wchar_t* b,size_t n) { return ::_wcsnicmp(a,b,n); }
extern "C" __attribute__((noreturn)) void __assert_fail(const char*,const char*,unsigned,const char*);
#ifndef __sighandler_t
typedef void (*__sighandler_t)(int);
#endif
#include "signal_api.hpp"
#define signal dnf_signal

// Win32 multimedia headers claim this application's own timeGetTime symbol.
#undef ERROR
#undef DELETE
#undef GetObject
#undef min
#undef max
#undef interface
#undef small
#undef near
#undef far
#undef IN
#undef OUT
#undef _MAX_PATH
#undef __int64
#include "linux_errno.hpp"
#endif
