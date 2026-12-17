#pragma once
#include <signal.h>
#include <sys/types.h>
typedef unsigned long dnf_sigset_t;
typedef void (*sighandler_t)(int);
#define sigset_t dnf_sigset_t
struct sigaction {
    void (*sa_handler)(int);
    sigset_t sa_mask;
    unsigned long sa_flags;
    void (*sa_sigaction)(int,void*,void*);
};
#ifndef SIGUSR1
#define SIGUSR1 10
#define SIGUSR2 12
#define SIGPIPE 13
#define SIGALRM 14
#define SIGBUS 7
#define SIGSTKFLT 16
#define SIGURG 23
#define SIGXCPU 24
#define SIGXFSZ 25
#define SIGSYS 31
#define SIGHUP 1
#define SIGCHLD 17
#define SIGSTOP 19
#define SIGTRAP 5
#define SIGQUIT 3
#endif
#define SA_RESTART 0x10000000
#define SA_INTERRUPT 0x20000000
#define SA_SIGINFO 4
#define SA_RESETHAND 0x80000000U
extern "C" int sigaction(int,const struct sigaction*,struct sigaction*);
extern "C" int sigemptyset(sigset_t*);
extern "C" int sigaddset(sigset_t*,int);
extern "C" int kill(pid_t,int);
extern "C" void dnf_dispatch_signal(int);
extern "C" sighandler_t dnf_signal(int,sighandler_t);
