#pragma once
#include <sys/types.h>
typedef int key_t;
#define IPC_PRIVATE 0
#define IPC_CREAT 01000
#define IPC_EXCL 02000
#define IPC_NOWAIT 04000
#define IPC_RMID 0
#define IPC_SET 1
#define IPC_STAT 2
struct ipc_perm{key_t __key;unsigned uid,gid,cuid,cgid;unsigned short mode;unsigned short __pad1;unsigned short __seq;unsigned short __pad2;unsigned long __unused1,__unused2;};
extern "C" key_t ftok(const char*,int);
