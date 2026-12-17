#pragma once
#include <sys/ipc.h>
#include <stddef.h>
#include <time.h>
#define SHM_RDONLY 010000
#define SHM_RND 020000
struct shmid_ds{ipc_perm shm_perm;size_t shm_segsz;time_t shm_atime;unsigned long __unused1;time_t shm_dtime;unsigned long __unused2;time_t shm_ctime;unsigned long __unused3;int shm_cpid,shm_lpid;unsigned long shm_nattch;unsigned long __unused4,__unused5;};
extern "C" int shmget(key_t,size_t,int);
extern "C" void* shmat(int,const void*,int);
extern "C" int shmdt(const void*);
extern "C" int shmctl(int,int,shmid_ds*);
