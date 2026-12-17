#pragma once
#include <sys/ipc.h>
#include <time.h>
#include <stddef.h>
#define SEM_UNDO 0x1000
#define GETPID 11
#define GETVAL 12
#define GETALL 13
#define GETNCNT 14
#define GETZCNT 15
#define SETVAL 16
#define SETALL 17
struct sembuf{unsigned short sem_num;short sem_op,sem_flg;};
struct semid_ds{ipc_perm sem_perm;time_t sem_otime;unsigned long __unused1;time_t sem_ctime;unsigned long __unused2;unsigned long sem_nsems,__unused3,__unused4;};
extern "C" int semget(key_t,int,int);
extern "C" int semop(int,sembuf*,size_t);
extern "C" int semctl(int,int,int,...);
