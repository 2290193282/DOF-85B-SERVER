#pragma once
#include_next <unistd.h>
#include <sys/types.h>
#ifndef _SC_CLK_TCK
#define _SC_CLK_TCK 2
#define _SC_OPEN_MAX 4
#define _SC_PAGESIZE 30
#define _SC_PAGE_SIZE _SC_PAGESIZE
#define _SC_NPROCESSORS_CONF 83
#define _SC_NPROCESSORS_ONLN 84
#define _SC_PHYS_PAGES 85
#define _SC_AVPHYS_PAGES 86
#endif
#ifdef __cplusplus
extern "C" {
#endif
long sysconf(int);
pid_t getppid(void);
#ifdef __cplusplus
}
#endif
