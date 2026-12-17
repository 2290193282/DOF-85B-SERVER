#pragma once
#include <sys/time.h>
typedef unsigned long rlim_t;
struct rlimit { rlim_t rlim_cur; rlim_t rlim_max; };
#define RLIMIT_CORE 4
#define RLIMIT_NOFILE 7
#define RLIMIT_STACK 3
#define RLIM_INFINITY (~0UL)
#define RUSAGE_SELF 0
struct rusage { timeval ru_utime,ru_stime; long ru_maxrss,ru_ixrss,ru_idrss,ru_isrss,ru_minflt,ru_majflt,ru_nswap,ru_inblock,ru_oublock,ru_msgsnd,ru_msgrcv,ru_nsignals,ru_nvcsw,ru_nivcsw; };
extern "C" int getrlimit(int,rlimit*);
extern "C" int setrlimit(int,const rlimit*);
extern "C" int getrusage(int,rusage*);
