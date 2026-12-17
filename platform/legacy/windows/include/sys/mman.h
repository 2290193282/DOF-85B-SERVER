#pragma once
#include <sys/types.h>
#include <stddef.h>
#define PROT_NONE 0
#define PROT_READ 1
#define PROT_WRITE 2
#define PROT_EXEC 4
#define MAP_SHARED 1
#define MAP_PRIVATE 2
#define MAP_FIXED 16
#define MAP_ANONYMOUS 32
#define MAP_ANON MAP_ANONYMOUS
#define MAP_FAILED ((void*)-1)
#define MS_ASYNC 1
#define MS_SYNC 4
#define MADV_DONTNEED 4
extern "C" void* mmap(void*,size_t,int,int,int,off_t);
extern "C" int munmap(void*,size_t);
extern "C" int mprotect(void*,size_t,int);
extern "C" int msync(void*,size_t,int);
extern "C" int madvise(void*,size_t,int);
extern "C" int shm_open(const char*,int,mode_t);
extern "C" int shm_unlink(const char*);
